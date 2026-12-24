// Domain: reference-materials
//参照資料: /api/projects/{pid}/references (server/src/routes/references.ts、reference-content.ts、lib/reference-access.ts)
#include "pf/areas/a09_references/routes.hpp"

#include "pf/areas/a09_references/reference_content.hpp"
#include "pf/areas/a09_references/rows.hpp"
#include "pf/areas/a09_references/whatwg_url.hpp"
#include "pf/areas/a10_acceptance_events/v8_json_error.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/text/js_lower.hpp"

namespace pf::references {

using namespace pf::http;
using portus::Reply;
using portus::RequestContext;

namespace {

const std::vector<std::string>& write_roles() {
	static const std::vector<std::string> roles = { "owner", "planner" };
	return roles;
}

zod::SchemaPtr target_kind_schema() { return zod::enum_({ "domain", "project", "object", "spec" }); }

const zod::Schema& create_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "target_kind", target_kind_schema() },
		{ "target_id", string()->min(1) },
		{ "url", string()->regex([](const std::string& s) { return parse_whatwg_url(s).has_value(); }, "Invalid url") },	//z.string().url()
		{ "title", string()->min(1)->max(200) },
		{ "description", nullish(string()->max(2000)) },
		{ "kind", optional(enum_({ "notion", "confluence", "google-docs", "google-sheet", "web", "figma", "github" })) },
		{ "display_mode", optional(enum_({ "link", "webview", "markdown" })) },
		{ "ordinal", optional(number()->int_()->min(0)) },
	});
	return *schema;
}

const zod::Schema& list_schema() {
	using namespace zod;
	static const auto schema = object({ { "target_kind", target_kind_schema() }, { "target_id", string()->min(1) } });
	return *schema;
}

//inferReferenceKind (db/schema/reference.ts)
std::string infer_kind(const std::string& url) {
	const std::string u = text::js_to_lower(url);
	const auto has = [&](const char* needle) { return u.find(needle) != std::string::npos; };
	if (has("notion.so") || has("notion.site")) return "notion";
	if (has("atlassian.net/wiki") || has("confluence")) return "confluence";
	if (has("docs.google.com/spreadsheet")) return "google-sheet";
	if (has("docs.google.com/document")) return "google-docs";
	if (has("figma.com")) return "figma";
	if (has("github.com")) return "github";
	return "web";
}

//requireReferenceTarget: 対象がこの project にあるか。kind は検査済みで、表の名前は要求の文字列から作らない
void require_target(db::Connection& db, const std::string& pid, const std::string& kind, const std::string& target_id) {
	const char* sql = kind == "project" ? "SELECT id FROM projects WHERE id=? AND id=? AND deleted_at IS NULL"
		: kind == "domain" ? "SELECT id FROM domains WHERE id=? AND project_id=?"
		: kind == "object" ? "SELECT id FROM objects WHERE id=? AND project_id=? AND deleted_at IS NULL"
		: "SELECT id FROM specs WHERE id=? AND project_id=? AND deleted_at IS NULL";
	auto stmt = db.prepare(sql);
	stmt.bind_text(1, target_id);
	stmt.bind_text(2, pid);
	if (!stmt.first([](const db::Row&) { return true; })) throw AppError::not_found("reference_target_not_found");
}

//requireProjectReference: 必ず project と id の両方で絞る
Json require_reference(db::Connection& db, const std::string& pid, const std::string& rid) {
	auto stmt = db.prepare(db::select_from(db::external_references()) + " WHERE (\"project_id\" = ? AND \"id\" = ?) LIMIT ?");
	stmt.bind_text(1, pid);
	stmt.bind_text(2, rid);
	stmt.bind_int64(3, 1);
	auto row = stmt.first([](const db::Row& r) { return db::read_row(r, db::external_references()); });
	if (!row) throw AppError::not_found();
	return std::move(*row);
}

Reply list_references(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, all_roles());
	Json input = Json::object();
	for (const char* key : { "target_kind", "target_id" })
		if (auto value = hono_query(ctx.raw_query, key)) input[key] = std::move(*value);
	const auto parsed = zod::safe_parse(list_schema(), &input);
	if (!parsed.success()) throw AppError::bad_request("bad_query", parsed.flatten());
	const std::string kind = parsed.data->at("target_kind").get<std::string>(), target_id = parsed.data->at("target_id").get<std::string>();
	require_target(*lease, pid, kind, target_id);
	auto stmt = lease->prepare(db::select_from(db::external_references())
		+ " WHERE (\"project_id\" = ? AND \"target_kind\" = ? AND \"target_id\" = ?) ORDER BY \"ordinal\" ASC, \"created_at\" ASC");
	stmt.bind_all(pid, kind, target_id);
	Json items = Json::array();
	stmt.for_each([&](const db::Row& row) { items.push_back(db::read_row(row, db::external_references())); });
	return json_reply(Json{ { "items", std::move(items) } });
}

Reply create_reference(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, write_roles());
	const Json data = routes::parse_body(ctx, create_schema(), "bad_body");
	const auto text = [&](const char* key) { return data.at(key).get<std::string>(); };
	require_target(*lease, pid, text("target_kind"), text("target_id"));
	const std::string rid = new_ulid();
	auto insert = lease->prepare("INSERT INTO \"external_references\" (\"id\", \"project_id\", \"target_kind\", \"target_id\", \"kind\", \"url\", "
		"\"title\", \"description\", \"display_mode\", \"ordinal\", \"created_by\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
	insert.bind_all(rid, pid, text("target_kind"), text("target_id"));
	insert.bind_text(5, data.contains("kind") ? text("kind") : infer_kind(text("url")));
	insert.bind_text(6, text("url"));
	insert.bind_text(7, text("title"));
	bind_prepared(insert, 8, value_or(data, "description", nullptr));
	bind_prepared(insert, 9, value_or(data, "display_mode", "link"));
	bind_prepared(insert, 10, value_or(data, "ordinal", 0));
	insert.bind_text(11, current_identity().user_id);
	insert.run();
	return json_reply(wrapped("reference", select_by_id(*lease, db::external_references(), rid)), 201);
}

Reply delete_reference(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid"), rid = path_param(ctx, "rid");
	require_role(*lease, pid, write_roles());
	require_reference(*lease, pid, rid);
	auto stmt = lease->prepare("DELETE FROM \"external_references\" WHERE (\"project_id\" = ? AND \"id\" = ?)");
	stmt.bind_all(pid, rid);
	stmt.run();
	return json_reply(Json{ { "ok", true } });
}

Reply reference_content(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid"), rid = path_param(ctx, "rid");
	Json ref;
	{
		//外部を待つ間は接続を持たない
		auto lease = open_db(app);
		require_role(*lease, pid, all_roles());
		ref = require_reference(*lease, pid, rid);
	}
	const std::string kind = ref.at("kind").get<std::string>(), url = ref.at("url").get<std::string>();
	ContentResult result;
	if (kind == "notion") result = fetch_notion(url);
	else if (kind == "google-docs") result = fetch_google_docs(url);
	else if (kind == "confluence") result = fetch_confluence(url);
	else return json_reply(Json{ { "error", "not_supported_for_kind" }, { "kind", kind }, { "fallback_url", url } }, 501);
	if (!result.ok) {
		return Reply(502, "{\"error\":\"fetch_failed\",\"message\":" + json::utf16_to_json(result.message)
			+ ",\"fallback_url\":" + lapilli::json::stringify(Json(url)) + "}", { { "content-type", "application/json" } });
	}
	return json_reply(Json{ { "kind", kind }, { "title", std::move(result.title) }, { "markdown", std::move(result.markdown) }, { "url", url },
		{ "fetched_at", now_timestamp() } });
}

}

void add_reference_routes(std::vector<portus::RouteDef>& r, const AppContext& app) {
	const std::string base = "/api/projects/{pid}/references";
	r.emplace_back("GET", base, [&app](RequestContext& ctx) { return list_references(app, ctx); });
	r.emplace_back("POST", base, [&app](RequestContext& ctx) { return create_reference(app, ctx); });
	r.emplace_back("DELETE", base + "/{rid}", [&app](RequestContext& ctx) { return delete_reference(app, ctx); });
	r.emplace_back("GET", base + "/{rid}/content", [&app](RequestContext& ctx) { return reference_content(app, ctx); });
}

}
