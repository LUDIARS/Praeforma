// Domain: spec-authoring
#include "pf/routes/generation.hpp"
#include "pf/routes/generation_prompts.hpp"
#include "pf/routes/fragment_core.hpp"

#include <cmath>
#include <functional>
#include <map>
#include <set>

#include "lapilli/js_math.hpp"
#include "lapilli/json.hpp"
#include "lapilli/text.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/events/management.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/routes/spec_schemas.hpp"
#include "pf/zod/zod.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

//--- 共通 ---

//Number(text ?? 0): pg は COUNT・SUM を文字列で返す。SUM は 0 行なら null
double number_or_zero(const db::Row& row, int index) {
	return row.is_null(index) ? 0 : row.number(index);
}

//"a", "b", … (select_from と同じ並び)
std::string column_list(const db::Table& table) {
	std::string out;
	for (const db::Column& c : table.columns) out += (out.empty() ? "\"" : ", \"") + c.name + "\"";
	return out;
}

Json fragment_row(const db::Row& row) { return db::read_row(row, db::spec_fragments()); }

//select().from(specFragments).where(inArray(id, ids))。並びは ids の順に揃える
std::vector<Json> fragments_by_ids(Connection& db, const std::vector<std::string>& ids) {
	if (ids.empty()) return {};
	std::string in;
	for (std::size_t i = 0; i < ids.size(); ++i) in += i == 0 ? "?" : ", ?";
	auto stmt = db.prepare(db::select_from(db::spec_fragments()) + " WHERE \"spec_fragments\".\"id\" IN (" + in + ")");
	for (std::size_t i = 0; i < ids.size(); ++i) stmt.bind_text(static_cast<int>(i + 1), ids[i]);
	std::map<std::string, Json> by_id;
	stmt.for_each([&](const db::Row& row) {
		Json item = fragment_row(row);
		const std::string id = item.at("id").get<std::string>();
		by_id.emplace(id, std::move(item));
	});
	std::vector<Json> out;
	for (const std::string& id : ids) {
		const auto it = by_id.find(id);
		if (it != by_id.end()) out.push_back(it->second);
	}
	return out;
}

//--- 断片 (routes/spec-fragments.ts) ---

const std::vector<std::string>& fragment_edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer", "programmer", "reviewer" };
	return roles;
}

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

//zod v3 の uuidRegex (/^[0-9a-fA-F]{8}\b-[0-9a-fA-F]{4}\b-…-[0-9a-fA-F]{12}$/i)。\b は 16 進と - の間なので必ず当たる
bool is_uuid(const std::string& s) {
	if (s.size() != 36) return false;
	for (std::size_t i = 0; i < s.size(); ++i) {
		const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
		if (dash ? s[i] != '-' : !is_hex(s[i])) return false;
	}
	return true;
}

const zod::Schema& fragment_create_schema() {
	using namespace zod;
	static const auto schema = object({
		//.refine(v => v.trim().length > 0): 文言の指定が無いので "Invalid input"
		{ "content", super_refine(string()->min(1)->max(20000), [](const Json& v, Context& ctx) {
			if (lapilli::text::js_trim(v.get<std::string>()).empty()) ctx.add("Invalid input");
		}) },
		{ "sourceEventId", string()->regex(is_uuid, "Invalid uuid") },
	})->strict();
	return *schema;
}

const zod::Schema& fragment_implementation_schema() {
	using namespace zod;
	static const auto schema = super_refine(object({
		{ "expectedRevision", number()->int_()->positive() },
		{ "implementationState", enum_({ "unverified", "unimplemented", "implemented" }) },
		{ "implementationEvidence", string()->max(4000) },
	})->strict(), [](const Json& v, Context& ctx) {
		if (v.at("implementationState").get<std::string>() == "implemented" &&
			lapilli::text::js_trim(v.at("implementationEvidence").get<std::string>()).empty()) {
			ctx.push(Json("implementationEvidence"));
			ctx.add("実装済には確認根拠を入力してください。");
			ctx.pop();
		}
	});
	return *schema;
}

//router.use('*', requireAuth, requireRole(VIEW)) と project の存在確認。役割を返す
std::string enter_fragments(Connection& db, const std::string& pid) {
	const std::string role = require_role(db, pid, all_roles());
	require_live_project(db, pid);
	return role;
}

//lib/fragment-disposition.ts の fragmentDispositions
std::map<std::string, Json> fragment_dispositions(Connection& db, const std::vector<std::string>& ids) {
	std::map<std::string, Json> result;
	if (ids.empty()) return result;
	std::string in;
	for (std::size_t i = 0; i < ids.size(); ++i) in += i == 0 ? "?" : ",?";
	auto stmt = db.prepare("SELECT r.fragment_id,r.disposition,r.reason,s.confirmed_version FROM spec_reconstruction_fragments r "
		"JOIN spec_reconstructions s ON s.id=r.reconstruction_id WHERE r.fragment_id IN (" + in + ")");
	for (std::size_t i = 0; i < ids.size(); ++i) stmt.bind_text(static_cast<int>(i + 1), ids[i]);
	stmt.for_each([&](const db::Row& row) {
		const auto disposition = row.optional_text(1);
		const auto reason = row.optional_text(2);
		const auto version = row.optional_text(3);
		Json d = Json::object();
		d["state"] = disposition && *disposition == "rejected" ? "rejected" : "integrated";
		d["reason"] = reason ? Json(std::string(*reason)) : Json(nullptr);
		d["version"] = version ? Json(std::string(*version)) : Json(nullptr);
		result[std::string(row.text(0))] = std::move(d);
	});
	return result;
}

Json pending_disposition() { return Json{ { "state", "pending" }, { "reason", nullptr }, { "version", nullptr } }; }

Reply fragments_cleanup_todo(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_fragments(db, pid);
	auto stmt = db.prepare("SELECT COUNT(*) AS pending_count FROM spec_fragments f WHERE f.project_id = ? AND NOT EXISTS ("
		"SELECT 1 FROM spec_reconstruction_fragments r WHERE r.fragment_id = f.id)");
	stmt.bind_all(pid);
	const double pending = stmt.first([](const db::Row& row) { return number_or_zero(row, 0); }).value_or(0);
	Json body = Json::object();
	body["pendingCount"] = pending;
	body["canReconstruct"] = role == "owner" || role == "planner";
	return json_reply(body);
}

Reply fragments_counts(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	enter_fragments(db, pid);
	auto stmt = db.prepare("SELECT SUM(CASE WHEN r.fragment_id IS NULL THEN 1 ELSE 0 END) AS pending, "
		"SUM(CASE WHEN r.fragment_id IS NOT NULL AND r.disposition<>'rejected' THEN 1 ELSE 0 END) AS integrated, "
		"SUM(CASE WHEN r.disposition='rejected' THEN 1 ELSE 0 END) AS rejected "
		"FROM spec_fragments f LEFT JOIN spec_reconstruction_fragments r ON r.fragment_id=f.id WHERE f.project_id=?");
	stmt.bind_all(pid);
	Json body = Json{ { "pending", 0 }, { "integrated", 0 }, { "rejected", 0 } };
	stmt.first([&](const db::Row& row) {
		body["pending"] = number_or_zero(row, 0);
		body["integrated"] = number_or_zero(row, 1);
		body["rejected"] = number_or_zero(row, 2);
		return true;
	});
	return json_reply(body);
}

Reply list_fragments(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_fragments(db, pid);
	const Page page = parse_pagination(ctx);
	if (std::trunc(page.limit) != page.limit || std::trunc(page.offset) != page.offset) throw AppError::bad_request("invalid_page");
	//parseDisposition (lib/fragment-disposition-param.ts)
	const auto raw = hono_query(ctx.raw_query, "disposition");
	std::optional<std::string> disposition;
	if (raw && !raw->empty()) {
		if (*raw != "pending" && *raw != "integrated" && *raw != "rejected") throw AppError::bad_request("invalid_disposition");
		disposition = *raw;
	}

	std::vector<Json> items;
	if (disposition) {
		//lib/fragment-filter.ts の filteredFragmentIds
		static const std::map<std::string, std::string> conditions = {
			{ "pending", "NOT EXISTS (SELECT 1 FROM spec_reconstruction_fragments r WHERE r.fragment_id=f.id)" },
			{ "integrated", "EXISTS (SELECT 1 FROM spec_reconstruction_fragments r WHERE r.fragment_id=f.id AND r.disposition<>'rejected')" },
			{ "rejected", "EXISTS (SELECT 1 FROM spec_reconstruction_fragments r WHERE r.fragment_id=f.id AND r.disposition='rejected')" },
		};
		auto stmt = db.prepare("SELECT f.id FROM spec_fragments f WHERE f.project_id=? AND " + conditions.at(*disposition) +
			" ORDER BY f.created_at DESC, f.id DESC LIMIT ? OFFSET ?");
		stmt.bind_text(1, pid);
		bind_number(stmt, 2, page.limit + 1);
		bind_number(stmt, 3, page.offset);
		std::vector<std::string> ids;
		stmt.for_each([&](const db::Row& row) { ids.emplace_back(row.text(0)); });
		items = fragments_by_ids(db, ids);
	} else {
		auto stmt = db.prepare(db::select_from(db::spec_fragments()) + " WHERE \"spec_fragments\".\"project_id\" = ? "
			"ORDER BY \"spec_fragments\".\"created_at\" desc, \"spec_fragments\".\"id\" desc LIMIT ? OFFSET ?");
		stmt.bind_text(1, pid);
		bind_number(stmt, 2, page.limit + 1);
		bind_number(stmt, 3, page.offset);
		stmt.for_each([&](const db::Row& row) { items.push_back(fragment_row(row)); });
	}
	const bool has_more = static_cast<double>(items.size()) > page.limit;
	if (has_more) items.resize(static_cast<std::size_t>(page.limit));
	std::vector<std::string> ids;
	for (const Json& item : items) ids.push_back(item.at("id").get<std::string>());
	const auto dispositions = fragment_dispositions(db, ids);
	Json out = Json::array();
	for (Json& item : items) {
		const auto it = dispositions.find(item.at("id").get<std::string>());
		item["disposition"] = it == dispositions.end() ? pending_disposition() : it->second;
		out.push_back(std::move(item));
	}
	Json body = Json::object();
	body["items"] = std::move(out);
	body["hasMore"] = has_more;
	body["canEdit"] = has_role(fragment_edit_roles(), role);
	body["limit"] = page.limit;
	body["offset"] = page.offset;
	return json_reply(body);
}

std::optional<Json> select_fragment_by_event(Connection& db, const std::string& pid, const std::string& source, const std::string& event) {
	auto stmt = db.prepare(db::select_from(db::spec_fragments()) + " WHERE (\"spec_fragments\".\"project_id\" = ? AND "
		"\"spec_fragments\".\"source\" = ? AND \"spec_fragments\".\"source_event_id\" = ?) LIMIT ?");
	stmt.bind_all(pid, source, event, 1);
	return stmt.first([](const db::Row& row) { return fragment_row(row); });
}

Reply create_fragment(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_fragments(db, pid), fragment_edit_roles());
	enforce_body_limit(ctx, 131072);
	const Json data = parse_body(ctx, fragment_create_schema(), "invalid_fragment");
	//ブラウザからは Cc の出どころを名乗れない
	const std::string source = "pf";
	const std::string content = data.at("content").get<std::string>();
	const std::string event = data.at("sourceEventId").get<std::string>();
	const std::string actor = current_identity().user_id;
	auto insert = db.prepare("INSERT INTO \"spec_fragments\" (\"id\", \"project_id\", \"content\", \"source\", \"source_event_id\", "
		"\"created_by\", \"created_at\", \"implementation_state\", \"implementation_evidence\", \"implementation_updated_by\", "
		"\"implementation_updated_at\", \"revision\") VALUES (?, ?, ?, ?, ?, ?, default, default, default, default, default, default) "
		"ON CONFLICT (\"project_id\",\"source\",\"source_event_id\") DO NOTHING RETURNING " + column_list(db::spec_fragments()));
	insert.bind_all(new_ulid(), pid, content, source, event, actor);
	if (const auto fragment = insert.first([](const db::Row& row) { return fragment_row(row); })) {
		const Json& created_at = fragment->at("createdAt");
		events::publish_management_change({ "spec", "created", pid, fragment->at("id").get<std::string>(), "fragment:created",
			created_at.is_string() ? std::optional(created_at.get<std::string>()) : std::nullopt });
		return json_reply(Json{ { "fragment", *fragment }, { "replayed", false } }, 201);
	}
	const auto existing = select_fragment_by_event(db, pid, source, event);
	if (!existing || existing->at("content") != Json(content) || existing->at("createdBy") != Json(actor))
		throw AppError::conflict("fragment_event_conflict");
	return json_reply(Json{ { "fragment", *existing }, { "replayed", true } });
}

Reply update_fragment_implementation(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_fragments(db, pid), fragment_edit_roles());
	enforce_body_limit(ctx, 32768);
	const Json data = parse_body(ctx, fragment_implementation_schema(), "invalid_implementation_state");
	const std::string fid = path_param(ctx, "fid");
	{
		auto stmt = db.prepare("SELECT \"id\" FROM \"spec_fragments\" WHERE (\"spec_fragments\".\"project_id\" = ? AND \"spec_fragments\".\"id\" = ?) LIMIT ?");
		stmt.bind_all(pid, fid, 1);
		if (!stmt.first([](const db::Row&) { return true; })) throw AppError::not_found("fragment_not_found");
	}
	const auto expected = data.at("expectedRevision").get<std::int64_t>();
	auto update = db.prepare("UPDATE \"spec_fragments\" SET \"implementation_state\" = ?, \"implementation_evidence\" = ?, "
		"\"implementation_updated_by\" = ?, \"implementation_updated_at\" = ?, \"revision\" = ? WHERE ((\"spec_fragments\".\"project_id\" = ? "
		"AND \"spec_fragments\".\"id\" = ?) AND \"spec_fragments\".\"revision\" = ?) RETURNING \"id\"");
	update.bind_all(data.at("implementationState").get<std::string>(), data.at("implementationEvidence").get<std::string>(),
		current_identity().user_id, now_timestamp());
	update.bind_int64(5, expected + 1);
	update.bind_text(6, pid);
	update.bind_text(7, fid);
	update.bind_int64(8, expected);
	if (!update.first([](const db::Row&) { return true; })) throw AppError::conflict("fragment_revision_conflict");
	const auto rows = fragments_by_ids(db, { fid });
	return json_reply(Json{ { "fragment", rows.at(0) } });
}

//--- スプリント (routes/spec-sprints.ts、lib/spec-sprint-store.ts) ---

const std::vector<std::string>& sprint_edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer", "programmer", "reviewer" };
	return roles;
}

constexpr const char* kSprintSummarySql = "SELECT s.id,s.project_id,s.title,s.goal,s.created_by,s.created_at,"
	" COUNT(f.id) AS total,"
	" SUM(CASE WHEN f.implementation_state='implemented' THEN 1 ELSE 0 END) AS implemented,"
	" SUM(CASE WHEN f.implementation_state='unimplemented' THEN 1 ELSE 0 END) AS unimplemented,"
	" SUM(CASE WHEN f.implementation_state='unverified' THEN 1 ELSE 0 END) AS unverified,"
	" SUM(CASE WHEN r.fragment_id IS NOT NULL THEN 1 ELSE 0 END) AS reconstructed,"
	" SUM(CASE WHEN f.id IS NOT NULL AND r.fragment_id IS NULL AND f.implementation_state<>'implemented' THEN 1 ELSE 0 END) AS pending_not_implemented"
	" FROM spec_sprints s"
	" LEFT JOIN spec_sprint_fragments sf ON sf.sprint_id=s.id"
	" LEFT JOIN spec_fragments f ON f.id=sf.fragment_id"
	" LEFT JOIN spec_reconstruction_fragments r ON r.fragment_id=f.id";
constexpr const char* kSprintGroupBy = " GROUP BY s.id,s.project_id,s.title,s.goal,s.created_by,s.created_at";

//toSprint と shared/spec-sprints.ts の sprintStage
Json to_sprint(const db::Row& row) {
	const double total = number_or_zero(row, 6), reconstructed = number_or_zero(row, 10), pending_not_implemented = number_or_zero(row, 11);
	Json counts = Json::object();
	counts["total"] = total;
	counts["implemented"] = number_or_zero(row, 7);
	counts["unimplemented"] = number_or_zero(row, 8);
	counts["unverified"] = number_or_zero(row, 9);
	counts["reconstructed"] = reconstructed;
	counts["pendingNotImplemented"] = pending_not_implemented;
	const std::string stage = total == 0 ? "empty" : total - reconstructed == 0 ? "structured" : pending_not_implemented == 0 ? "ready" : "checking";
	Json sprint = Json::object();
	sprint["id"] = std::string(row.text(0));
	sprint["projectId"] = std::string(row.text(1));
	sprint["title"] = std::string(row.text(2));
	sprint["goal"] = std::string(row.text(3));
	sprint["createdBy"] = std::string(row.text(4));
	sprint["createdAt"] = std::string(row.text(5));
	sprint["counts"] = std::move(counts);
	sprint["stage"] = stage;
	return sprint;
}

Json read_sprint(Connection& db, const std::string& pid, const std::string& sid) {
	auto stmt = db.prepare(std::string(kSprintSummarySql) + " WHERE s.project_id=? AND s.id=?" + kSprintGroupBy);
	stmt.bind_all(pid, sid);
	const auto sprint = stmt.first([](const db::Row& row) { return to_sprint(row); });
	if (!sprint) throw AppError::not_found("sprint_not_found");
	return *sprint;
}

Json sprint_permissions(const std::string& role) {
	return Json{ { "canEdit", has_role(sprint_edit_roles(), role) }, { "canReconstruct", role == "owner" || role == "planner" } };
}

//router.use('*', requireAuth, requireRole(VIEW), bodyLimit(32768)) と project の存在確認
std::string enter_sprints(Connection& db, const RequestContext& ctx, const std::string& pid) {
	const std::string role = require_role(db, pid, all_roles());
	enforce_body_limit(ctx, 32768);
	require_live_project(db, pid);
	return role;
}

const zod::Schema& sprint_create_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "title", string()->trim()->min(1)->max(200) },
		{ "goal", optional(string()->max(2000)) },
		{ "fragmentIds", optional(array(string()->min(1)->max(64), std::nullopt, 200)) },
	})->strict();
	return *schema;
}

const zod::Schema& sprint_add_schema() {
	using namespace zod;
	static const auto schema = object({ { "fragmentIds", array(string()->min(1)->max(64), 1, 200) } })->strict();
	return *schema;
}

//fragmentsToLink (PF-SPRINT-2): まだ結び付けていない id。同じスプリントに入っているものは何もしない
std::vector<std::string> fragments_to_link(Connection& db, const std::string& pid, const std::optional<std::string>& sid, const Json& ids) {
	std::vector<std::string> unique;
	for (const Json& id : ids)
		if (std::find(unique.begin(), unique.end(), id.get<std::string>()) == unique.end()) unique.push_back(id.get<std::string>());
	if (unique.empty()) return {};
	std::string in;
	for (std::size_t i = 0; i < unique.size(); ++i) in += i == 0 ? "?" : ",?";
	auto stmt = db.prepare("SELECT f.id, sf.sprint_id FROM spec_fragments f LEFT JOIN spec_sprint_fragments sf ON sf.fragment_id=f.id "
		"WHERE f.project_id=? AND f.id IN (" + in + ")");
	stmt.bind_text(1, pid);
	for (std::size_t i = 0; i < unique.size(); ++i) stmt.bind_text(static_cast<int>(i + 2), unique[i]);
	std::vector<std::pair<std::string, std::optional<std::string>>> rows;
	stmt.for_each([&](const db::Row& row) {
		const auto sprint = row.optional_text(1);
		rows.emplace_back(std::string(row.text(0)), sprint ? std::optional<std::string>(std::string(*sprint)) : std::nullopt);
	});
	if (rows.size() != unique.size()) throw AppError::not_found("fragment_not_found");
	for (const auto& [id, sprint] : rows)
		if (sprint && sprint != sid) throw AppError::conflict("fragment_in_other_sprint");
	std::vector<std::string> out;
	for (const auto& [id, sprint] : rows)
		if (!sprint) out.push_back(id);
	return out;
}

//linkSteps: 1 件ずつ入れ、1 行入らなければ 409 spec_version_conflict (versionBatch の affected)
void link_fragments(Connection& db, const std::string& pid, const std::string& sid, const std::vector<std::string>& ids,
	const std::string& actor, const std::string& at) {
	for (const std::string& id : ids) {
		auto stmt = db.prepare("INSERT INTO spec_sprint_fragments(fragment_id,sprint_id,added_by,added_at) "
			"SELECT f.id,?,?,? FROM spec_fragments f WHERE f.id=? AND f.project_id=? "
			"AND NOT EXISTS(SELECT 1 FROM spec_sprint_fragments x WHERE x.fragment_id=f.id) RETURNING fragment_id");
		stmt.bind_all(sid, actor, at, id, pid);
		std::size_t n = 0;
		stmt.for_each([&](const db::Row&) { ++n; });
		if (n != 1) throw AppError::conflict("spec_version_conflict");
	}
}

Reply list_sprints(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_sprints(db, ctx, pid);
	auto stmt = db.prepare(std::string(kSprintSummarySql) + " WHERE s.project_id=?" + kSprintGroupBy +
		" ORDER BY s.created_at DESC, s.id DESC LIMIT ? OFFSET ?");
	stmt.bind_text(1, pid);
	bind_number(stmt, 2, 100);
	bind_number(stmt, 3, 0);
	Json items = Json::array();
	stmt.for_each([&](const db::Row& row) { items.push_back(to_sprint(row)); });
	Json body = Json{ { "items", std::move(items) } };
	const Json permissions = sprint_permissions(role);
	for (auto it = permissions.begin(); it != permissions.end(); ++it) body[it.key()] = it.value();
	return json_reply(body);
}

Reply unassigned_fragments(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	enter_sprints(db, ctx, pid);
	//PF-SPRINT-8: 体系化済みの断片はもう未処理ではないので出さない
	auto stmt = db.prepare("SELECT f.id FROM spec_fragments f WHERE f.project_id=? "
		"AND NOT EXISTS(SELECT 1 FROM spec_sprint_fragments sf WHERE sf.fragment_id=f.id) "
		"AND NOT EXISTS(SELECT 1 FROM spec_reconstruction_fragments r WHERE r.fragment_id=f.id) ORDER BY f.id DESC LIMIT 200");
	stmt.bind_all(pid);
	std::vector<std::string> ids;
	stmt.for_each([&](const db::Row& row) { ids.emplace_back(row.text(0)); });
	Json items = Json::array();
	for (Json& item : fragments_by_ids(db, ids)) {
		item["reconstructed"] = false;
		items.push_back(std::move(item));
	}
	return json_reply(Json{ { "items", std::move(items) } });
}

Reply create_sprint(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_sprints(db, ctx, pid), sprint_edit_roles());
	const Json data = parse_body(ctx, sprint_create_schema(), "invalid_sprint");
	const Json* fragment_ids = field(data, "fragmentIds");
	const auto ids = fragments_to_link(db, pid, std::nullopt, fragment_ids ? *fragment_ids : Json::array());
	const std::string sid = new_ulid();
	const std::string at = now_timestamp();
	const std::string actor = current_identity().user_id;
	in_transaction(db, [&] {
		auto insert = db.prepare("INSERT INTO spec_sprints(id,project_id,title,goal,created_by,created_at) VALUES(?,?,?,?,?,?) RETURNING id");
		const Json* goal = field(data, "goal");
		insert.bind_all(sid, pid, data.at("title").get<std::string>(), goal ? goal->get<std::string>() : std::string(), actor, at);
		insert.run();
		link_fragments(db, pid, sid, ids, actor, at);
	});
	return json_reply(Json{ { "sprint", read_sprint(db, pid, sid) } }, 201);
}

Reply get_sprint(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_sprints(db, ctx, pid);
	const std::string sid = path_param(ctx, "sid");
	const Json sprint = read_sprint(db, pid, sid);
	//sprintFragments: この project の断片だけ、id の新しい順
	auto stmt = db.prepare("SELECT sf.fragment_id, CASE WHEN r.fragment_id IS NULL THEN 0 ELSE 1 END AS reconstructed "
		"FROM spec_sprint_fragments sf JOIN spec_fragments f ON f.id=sf.fragment_id AND f.project_id=? "
		"LEFT JOIN spec_reconstruction_fragments r ON r.fragment_id=sf.fragment_id WHERE sf.sprint_id=? ORDER BY sf.fragment_id DESC");
	stmt.bind_all(pid, sid);
	std::vector<std::string> ids;
	std::set<std::string> reconstructed;
	stmt.for_each([&](const db::Row& row) {
		ids.emplace_back(row.text(0));
		if (row.text(1) == "1") reconstructed.insert(ids.back());
	});
	Json fragments = Json::array();
	for (Json& item : fragments_by_ids(db, ids)) {
		item["reconstructed"] = reconstructed.count(item.at("id").get<std::string>()) > 0;
		fragments.push_back(std::move(item));
	}
	Json body = Json::object();
	body["sprint"] = sprint;
	body["fragments"] = std::move(fragments);
	const Json permissions = sprint_permissions(role);
	for (auto it = permissions.begin(); it != permissions.end(); ++it) body[it.key()] = it.value();
	return json_reply(body);
}

Reply add_sprint_fragments(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_sprints(db, ctx, pid), sprint_edit_roles());
	const Json data = parse_body(ctx, sprint_add_schema(), "invalid_sprint_fragments");
	const std::string sid = path_param(ctx, "sid");
	read_sprint(db, pid, sid);
	const auto ids = fragments_to_link(db, pid, sid, data.at("fragmentIds"));
	if (!ids.empty()) {
		const std::string at = now_timestamp();
		in_transaction(db, [&] { link_fragments(db, pid, sid, ids, current_identity().user_id, at); });
	}
	return json_reply(Json{ { "sprint", read_sprint(db, pid, sid) } });
}

Reply remove_sprint_fragment(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_sprints(db, ctx, pid), sprint_edit_roles());
	const std::string sid = path_param(ctx, "sid");
	const std::string fid = path_param(ctx, "fid");
	read_sprint(db, pid, sid);
	//PF-SPRINT-3: 体系化済みの断片は出どころとしてスプリントに残す
	auto link = db.prepare("SELECT r.fragment_id AS reconstructed FROM spec_sprint_fragments sf "
		"LEFT JOIN spec_reconstruction_fragments r ON r.fragment_id=sf.fragment_id WHERE sf.sprint_id=? AND sf.fragment_id=?");
	link.bind_all(sid, fid);
	const auto structured = link.first([](const db::Row& row) {
		const auto v = row.optional_text(0);
		return v.has_value();
	});
	if (!structured) throw AppError::not_found("fragment_not_in_sprint");
	if (*structured) throw AppError::conflict("fragment_already_structured");
	in_transaction(db, [&] {
		auto del = db.prepare("DELETE FROM spec_sprint_fragments WHERE sprint_id=? AND fragment_id=? "
			"AND NOT EXISTS(SELECT 1 FROM spec_reconstruction_fragments r WHERE r.fragment_id=?) RETURNING fragment_id");
		del.bind_all(sid, fid, fid);
		std::size_t n = 0;
		del.for_each([&](const db::Row&) { ++n; });
		if (n != 1) throw AppError::conflict("spec_version_conflict");
	});
	return json_reply(Json{ { "sprint", read_sprint(db, pid, sid) } });
}

//--- 仕様の版 (routes/spec-versions.ts と lib/reconstruction-*.ts) ---
//  案を作る (POST /reconstructions・/reconstructions/external) は Node のメモリの多重実行の印を使うので Node に残す

const std::vector<std::string>& version_edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner" };
	return roles;
}

struct Head {
	double major = 0, minor = 0, patch = 0, revision = 0;
};

Json head_json(const Head& h) {
	Json out = Json::object();
	out["major"] = h.major;
	out["minor"] = h.minor;
	out["patch"] = h.patch;
	out["revision"] = h.revision;
	return out;
}

std::string version_label(const Head& h) {
	return lapilli::json::number_to_js_string(h.major) + "." + lapilli::json::number_to_js_string(h.minor) + "." +
		lapilli::json::number_to_js_string(h.patch);
}

//nextSpecVersion
Head next_version(const Head& h, const std::string& kind) {
	return { h.major + (kind == "major" ? 1 : 0), kind == "major" ? 0 : h.minor + (kind == "minor" ? 1 : 0), kind == "patch" ? h.patch + 1 : 0, h.revision + 1 };
}

Head read_spec_head(Connection& db, const std::string& pid) {
	auto stmt = db.prepare("SELECT major,minor,patch,revision FROM spec_version_heads WHERE project_id=?");
	stmt.bind_all(pid);
	const auto head = stmt.first([](const db::Row& r) {
		return Head{ r.number(0), r.number(1), r.number(2), r.number(3) };
	});
	return head.value_or(Head{});
}

Head head_from(const Json& j) {
	return { j.at("major").get<double>(), j.at("minor").get<double>(), j.at("patch").get<double>(), j.at("revision").get<double>() };
}

//node-postgres の値: 文字列・数値 (String(n))・null
void bind_values(db::Statement& stmt, const std::vector<Json>& args) {
	stmt.reset();
	int i = 1;
	for (const Json& a : args) {
		if (a.is_null()) stmt.bind_null(i);
		else if (a.is_number()) stmt.bind_number(i, a.get<double>());
		else if (a.is_string()) stmt.bind_text(i, a.get<std::string>());
		else stmt.bind_text(i, lapilli::json::stringify(a));
		++i;
	}
}

//列 0 の値の列 (NULL は空文字)
std::vector<std::string> first_column(Connection& db, const std::string& sql, const std::vector<Json>& args) {
	auto stmt = db.prepare(sql);
	bind_values(stmt, args);
	std::vector<std::string> out;
	stmt.for_each([&](const db::Row& r) { out.emplace_back(r.text(0)); });
	return out;
}

//isDeepStrictEqual (JSON の値どうし。キーの順は問わない)
bool deep_equal(const Json& a, const Json& b) {
	if (a.is_number() && b.is_number()) return a.get<double>() == b.get<double>();
	if (a.type() != b.type()) return false;
	if (a.is_object()) {
		if (a.size() != b.size()) return false;
		for (auto it = a.begin(); it != a.end(); ++it) {
			const auto other = b.find(it.key());
			if (other == b.end() || !deep_equal(it.value(), *other)) return false;
		}
		return true;
	}
	if (a.is_array()) {
		if (a.size() != b.size()) return false;
		for (std::size_t i = 0; i < a.size(); ++i)
			if (!deep_equal(a[i], b[i])) return false;
		return true;
	}
	return a == b;
}

bool js_truthy(const Json* v) {
	if (!v || v->is_null()) return false;
	if (v->is_boolean()) return v->get<bool>();
	if (v->is_number()) return v->get<double>() != 0;
	if (v->is_string()) return !v->get_ref<const std::string&>().empty();
	return true;
}

//parseSpecTerms: 文字列なら JSON.parse、null なら []。形を外れていれば ZodError (500)
Json parse_spec_terms(const std::optional<std::string>& raw, const zod::Schema& schema) {
	Json value = raw ? lapilli::json::parse(*raw) : Json::array();
	if (value.is_string()) value = lapilli::json::parse(value.get<std::string>());
	if (value.is_null()) value = Json::array();
	const zod::Result r = zod::safe_parse(schema, &value);
	if (!r.success()) throw std::runtime_error("ZodError");
	return *r.data;
}

//reconstructionMaterial: sprint_id はそのスプリントの未処理断片、fragment_ids は外部案が指定した断片だけ
Json reconstruction_material(Connection& db, const std::string& pid, const Json* sprint_id, const Json* fragment_ids) {
	static const auto measurements = spec_measurements_schema();
	static const auto contracts = spec_contracts_schema();
	const bool in_sprint = js_truthy(sprint_id);
	std::vector<Json> specs;
	{
		auto stmt = db.prepare("SELECT id,code,title,description,version,priority,category,status,preconditions,postconditions,measurements,contracts "
			"FROM specs WHERE project_id=? AND deleted_at IS NULL ORDER BY id LIMIT 501");
		stmt.bind_all(pid);
		stmt.for_each([&](const db::Row& r) {
			Json s = Json::object();
			s["id"] = std::string(r.text(0));
			s["code"] = std::string(r.text(1));
			s["title"] = std::string(r.text(2));
			s["description"] = r.is_null(3) ? Json() : Json(std::string(r.text(3)));
			s["version"] = r.number(4);
			s["domainIds"] = Json::array();
			s["priority"] = std::string(r.text(5));
			s["category"] = std::string(r.text(6));
			s["status"] = std::string(r.text(7));
			s["preconditions"] = r.is_null(8) ? Json() : lapilli::json::parse(r.text(8));
			s["postconditions"] = r.is_null(9) ? Json() : lapilli::json::parse(r.text(9));
			s["measurements"] = parse_spec_terms(r.optional_text(10), *measurements);
			s["contracts"] = parse_spec_terms(r.optional_text(11), *contracts);
			specs.push_back(std::move(s));
		});
	}
	//pendingFragments
	std::string base = "SELECT id,content,revision FROM spec_fragments WHERE project_id=? AND NOT EXISTS(SELECT 1 FROM spec_reconstruction_fragments r WHERE r.fragment_id=spec_fragments.id)";
	std::vector<Json> args = { Json(pid) };
	if (in_sprint) {
		base += " AND EXISTS(SELECT 1 FROM spec_sprint_fragments sf WHERE sf.fragment_id=spec_fragments.id AND sf.sprint_id=?)";
		args.push_back(*sprint_id);
	}
	std::string fragment_sql;
	std::size_t expected = 0;
	if (!fragment_ids) {
		fragment_sql = base + " ORDER BY id LIMIT 501";
	} else {
		if (!fragment_ids->is_array()) throw std::runtime_error("fragmentIds is not iterable");
		std::vector<Json> ids;
		for (const Json& id : *fragment_ids) {
			bool dup = false;
			for (const Json& seen : ids) dup = dup || seen == id;
			if (!dup) ids.push_back(id);
		}
		if (ids.size() != fragment_ids->size()) throw AppError::bad_request("invalid_reconstruction_fragment");
		std::string in;
		for (std::size_t i = 0; i < ids.size(); ++i) in += i ? ",?" : "?";
		fragment_sql = base + " AND id IN (" + in + ") ORDER BY id";
		for (const Json& id : ids) args.push_back(id);
		expected = ids.size();
	}
	Json fragments = Json::array();
	{
		auto stmt = db.prepare(fragment_sql);
		bind_values(stmt, args);
		stmt.for_each([&](const db::Row& r) {
			fragments.push_back(Json{ { "id", std::string(r.text(0)) }, { "content", std::string(r.text(1)) }, { "revision", r.number(2) } });
		});
	}
	if (fragment_ids && fragments.size() != expected) throw AppError::conflict("reconstruction_fragment_unavailable");
	Json domains = Json::array();
	{
		auto stmt = db.prepare("SELECT id,name FROM domains WHERE project_id=? ORDER BY id");
		stmt.bind_all(pid);
		stmt.for_each([&](const db::Row& r) { domains.push_back(Json{ { "id", std::string(r.text(0)) }, { "name", std::string(r.text(1)) } }); });
	}
	{
		auto stmt = db.prepare("SELECT t.spec_id,t.ref_id FROM spec_targets t JOIN specs s ON s.id=t.spec_id WHERE s.project_id=? AND t.kind='domain' ORDER BY t.ref_id");
		stmt.bind_all(pid);
		stmt.for_each([&](const db::Row& r) {
			const std::string spec_id(r.text(0));
			for (Json& s : specs)
				if (s.at("id") == spec_id) s["domainIds"].push_back(std::string(r.text(1)));
		});
	}
	if (specs.size() > 500 || fragments.size() > 500) throw AppError("reconstruction_material_too_large", 413);
	Json material = Json::object();
	material["head"] = head_json(read_spec_head(db, pid));
	material["specs"] = Json(specs);
	material["fragments"] = std::move(fragments);
	material["domains"] = std::move(domains);
	if (in_sprint) material["sprintId"] = *sprint_id;
	return material;
}

const Json* find_by(const Json& list, const char* key, const Json* value) {
	if (!value) return nullptr;
	for (const Json& item : list)
		if (const Json* v = field(item, key); v && *v == *value) return &item;
	return nullptr;
}

//validateReconstruction
void validate_reconstruction(const Json& material, const Json& plan) {
	std::set<std::string> seen, specs;
	const Json& fragments = material.at("fragments");
	const auto known_fragment = [&](const Json& id) { return find_by(fragments, "id", &id) != nullptr; };
	for (const Json& change : plan.at("changes")) {
		const Json* spec_id = field(change, "specId");
		const Json* existing = spec_id && !spec_id->is_null() ? find_by(material.at("specs"), "id", spec_id) : nullptr;
		const bool known_domain = find_by(material.at("domains"), "id", field(change, "domainId")) != nullptr;
		bool bad_target = !known_domain;
		if (!bad_target && js_truthy(spec_id)) {
			bool in_domains = false;
			if (existing)
				for (const Json& d : existing->at("domainIds")) in_domains = in_domains || d == change.at("domainId");
			bad_target = !existing || specs.count(spec_id->get<std::string>()) || !in_domains;
		}
		if (bad_target) throw AppError::bad_request("invalid_reconstruction_target");
		if (js_truthy(spec_id)) specs.insert(spec_id->get<std::string>());
		for (const Json& id : change.at("fragmentIds")) {
			if (seen.count(id.get<std::string>()) || !known_fragment(id)) throw AppError::bad_request("invalid_reconstruction_fragment");
			seen.insert(id.get<std::string>());
		}
	}
	std::vector<const Json*> items;
	for (const Json& item : plan.at("deferred")) items.push_back(&item);
	if (const Json* rejected = field(plan, "rejected"); rejected && !rejected->is_null())
		for (const Json& item : *rejected) items.push_back(&item);
	for (const Json* item : items) {
		const Json& id = item->at("fragmentId");
		if (seen.count(id.get<std::string>()) || !known_fragment(id)) throw AppError::bad_request("invalid_reconstruction_fragment");
		seen.insert(id.get<std::string>());
	}
	if (seen.size() != fragments.size()) throw AppError::bad_request("unaccounted_reconstruction_fragment");
}

//applyDecision: 棄却した変更は案から外し、その出典断片を理由付きの棄却にする
Json apply_decision(const Json& plan, const Json& decision) {
	const Json& changes = plan.at("changes");
	std::map<double, std::string> reasons;
	for (const Json& item : decision.at("rejectedChanges")) {
		const double index = item.at("index").get<double>();
		if (index >= static_cast<double>(changes.size()) || reasons.count(index)) throw AppError::bad_request("invalid_reconstruction_decision");
		reasons.emplace(index, item.at("reason").get<std::string>());
	}
	Json kept = Json::array();
	Json rejected = Json::array();
	if (const Json* before = field(plan, "rejected"); before && !before->is_null())
		for (const Json& item : *before) rejected.push_back(item);
	Json added = Json::array();
	for (std::size_t i = 0; i < changes.size(); ++i) {
		const auto it = reasons.find(static_cast<double>(i));
		if (it == reasons.end()) {
			kept.push_back(changes[i]);
			continue;
		}
		for (const Json& id : changes[i].at("fragmentIds")) added.push_back(Json{ { "fragmentId", id }, { "reason", it->second } });
	}
	for (Json& item : added) rejected.push_back(std::move(item));
	Json out = plan;
	out["changes"] = std::move(kept);
	out["rejected"] = std::move(rejected);
	return out;
}

//versionBatch の段: lock は FOR UPDATE を付けて読み、行が条件に合わなければ 409。affected は変わった行の数を確かめる
void lock_check(Connection& db, const std::string& sql, const std::vector<Json>& args, const std::function<bool(const std::vector<std::string>&)>& ok) {
	if (!ok(first_column(db, sql + " FOR UPDATE", args))) throw AppError::conflict("spec_version_conflict");
}
void expect_affected(Connection& db, const std::string& sql, const std::vector<Json>& args) {
	if (first_column(db, sql + " RETURNING 1", args).size() != 1) throw AppError::conflict("spec_version_conflict");
}
void exec_with(Connection& db, const std::string& sql, const std::vector<Json>& args) { first_column(db, sql, args); }

void version_start(Connection& db, const std::string& pid, const Head& head) {
	lock_check(db, "SELECT id FROM projects WHERE id=? AND deleted_at IS NULL", { Json(pid) }, [](const auto& rows) { return rows.size() == 1; });
	exec_with(db, "INSERT INTO spec_version_heads(project_id) VALUES(?) ON CONFLICT DO NOTHING", { Json(pid) });
	expect_affected(db, "UPDATE spec_version_heads SET suppress=1 WHERE project_id=? AND revision=? AND suppress=0", { Json(pid), Json(head.revision) });
}

void version_finish(Connection& db, const std::string& pid, const Head& head, const std::string& kind, const Json& payload) {
	const Head next = next_version(head, kind);
	expect_affected(db, "UPDATE spec_version_heads SET major=?,minor=?,patch=?,revision=?,suppress=0 WHERE project_id=?",
		{ Json(next.major), Json(next.minor), Json(next.patch), Json(next.revision), Json(pid) });
	expect_affected(db, "INSERT INTO spec_version_logs(id,project_id,version,revision,kind,payload,created_at) VALUES(?,?,?,?,?,?,?)",
		{ Json(new_ulid()), Json(pid), Json(version_label(next)), Json(next.revision), Json(kind == "minor" ? "reconstruction" : "release"),
			Json(lapilli::json::stringify(payload)), Json(now_timestamp()) });
}

//confirmReconstruction
std::string confirm_reconstruction(Connection& db, const std::string& pid, const Json& proposal, const Json& plan, const std::string& actor) {
	const Json& material = proposal.at("material");
	//先に資料が変わっていないかを見る (版の確定は下のトランザクションで行ごとに確かめ直す)
	if (!deep_equal(reconstruction_material(db, pid, field(material, "sprintId"), field(proposal, "fragmentScope")), material))
		throw AppError::conflict("reconstruction_source_changed");
	Json rejected = Json::array();
	if (const Json* r = field(plan, "rejected"); r && !r->is_null()) rejected = *r;
	const Json& all_changes = plan.at("changes");
	if (all_changes.empty() && rejected.empty()) throw AppError::bad_request("reconstruction_no_changes");
	const Json& specs = material.at("specs");
	std::vector<const Json*> changes;
	for (const Json& change : all_changes) {
		const Json* before = find_by(specs, "id", field(change, "specId"));
		const Json* m = field(change, "measurements");
		const Json* c = field(change, "contracts");
		if (!before || before->at("title") != change.at("title") || before->at("description") != change.at("description") ||
			(m && !deep_equal(*m, before->at("measurements"))) || (c && !deep_equal(*c, before->at("contracts")))) {
			changes.push_back(&change);
		}
	}
	const Head head = head_from(material.at("head"));
	const std::string timestamp = now_timestamp();
	const Head next = next_version(head, "minor");
	const std::string version = version_label(next);
	in_transaction(db, [&] {
		version_start(db, pid, head);
		for (const Json& spec : specs) {
			lock_check(db, "SELECT id FROM specs WHERE id=? AND project_id=? AND version=? AND deleted_at IS NULL", { spec.at("id"), Json(pid), spec.at("version") },
				[](const auto& rows) { return rows.size() == 1; });
			const Json& domain_ids = spec.at("domainIds");
			lock_check(db, "SELECT ref_id FROM spec_targets WHERE spec_id=? AND kind='domain' ORDER BY ref_id", { spec.at("id") }, [&](const auto& rows) {
				Json list = Json::array();
				for (const std::string& r : rows) list.push_back(r);
				return lapilli::json::stringify(list) == lapilli::json::stringify(domain_ids);
			});
		}
		for (const Json& fragment : material.at("fragments")) {
			lock_check(db, "SELECT id FROM spec_fragments WHERE id=? AND project_id=? AND revision=?", { fragment.at("id"), Json(pid), fragment.at("revision") },
				[](const auto& rows) { return rows.size() == 1; });
		}
		Json logs = Json::array();
		for (const Json* change : changes) {
			const Json* before = find_by(specs, "id", field(*change, "specId"));
			const std::string id = before ? before->at("id").get<std::string>() : new_ulid();
			lock_check(db, "SELECT id FROM domains WHERE id=? AND project_id=?", { change->at("domainId"), Json(pid) }, [](const auto& rows) { return rows.size() == 1; });
			//計測・契約は省略なら既存のまま
			const auto terms = [&](const char* key) {
				const Json* v = field(*change, key);
				if (v && !v->is_null()) return lapilli::json::stringify(*v);
				if (before) {
					const Json* b = field(*before, key);
					if (b && !b->is_null()) return lapilli::json::stringify(*b);
				}
				return std::string("[]");
			};
			const std::string measurements = terms("measurements"), contracts = terms("contracts");
			if (before) {
				expect_affected(db, "UPDATE specs SET title=?,description=?,measurements=?,contracts=?,version=version+1,updated_at=? WHERE id=? AND project_id=? AND version=? AND deleted_at IS NULL",
					{ change->at("title"), change->at("description"), Json(measurements), Json(contracts), Json(timestamp), Json(id), Json(pid), before->at("version") });
			} else {
				expect_affected(db, "INSERT INTO specs(id,project_id,code,title,description,measurements,contracts,created_by,created_at,updated_at) VALUES(?,?,?,?,?,?,?,?,?,?)",
					{ Json(id), Json(pid), Json("REC-" + id), change->at("title"), change->at("description"), Json(measurements), Json(contracts), Json(actor), Json(timestamp), Json(timestamp) });
				expect_affected(db, "INSERT INTO spec_targets(spec_id,kind,ref_id) VALUES(?,?,?)", { Json(id), Json("domain"), change->at("domainId") });
			}
			Json after = *change;
			after["id"] = id;
			Json used = Json::array();
			for (const Json& f : material.at("fragments")) {
				bool hit = false;
				for (const Json& fid : change->at("fragmentIds")) hit = hit || fid == f.at("id");
				if (hit) used.push_back(f);
			}
			Json entry = Json::object();
			entry["id"] = id;
			entry["before"] = before ? *before : Json();
			entry["after"] = std::move(after);
			entry["fragments"] = std::move(used);
			logs.push_back(std::move(entry));
		}
		Json integrated = Json::array();
		for (const Json& change : all_changes) {
			for (const Json& fragment : change.at("fragmentIds")) {
				expect_affected(db, "INSERT INTO spec_reconstruction_fragments(fragment_id,reconstruction_id,disposition) VALUES(?,?,'integrated')", { fragment, proposal.at("id") });
				integrated.push_back(fragment);
			}
		}
		Json rejected_log = Json::array();
		for (const Json& item : rejected) {
			expect_affected(db, "INSERT INTO spec_reconstruction_fragments(fragment_id,reconstruction_id,disposition,reason) VALUES(?,?,'rejected',?)",
				{ item.at("fragmentId"), proposal.at("id"), item.at("reason") });
			Json entry = item;
			const Json* f = find_by(material.at("fragments"), "id", &item.at("fragmentId"));
			entry["content"] = f ? f->at("content") : Json();
			rejected_log.push_back(std::move(entry));
		}
		expect_affected(db, "UPDATE spec_reconstructions SET confirmed_version=? WHERE id=? AND project_id=? AND confirmed_version IS NULL",
			{ Json(version), proposal.at("id"), Json(pid) });
		Json payload = Json::object();
		payload["actor"] = actor;
		payload["changes"] = std::move(logs);
		payload["integratedFragments"] = std::move(integrated);
		if (const Json* deferred = field(plan, "deferred")) payload["deferred"] = *deferred;
		payload["rejected"] = std::move(rejected_log);
		version_finish(db, pid, head, "minor", payload);
	});
	events::publish_management_change({ "spec", "updated", pid, proposal.at("id").get<std::string>(), "reconstruction:confirmed", std::nullopt, "ai" });
	return version;
}

Json stored_proposal(const db::Row& row, int column) { return lapilli::json::parse(row.text(column)); }

//sprintProposal: スプリントの未確定案、またはそのスプリントの断片だけを指定した外部案
Json sprint_proposal(Connection& db, const std::string& pid, const std::string& sid) {
	std::set<std::string> members;
	for (const std::string& id : first_column(db, "SELECT fragment_id FROM spec_sprint_fragments WHERE sprint_id=?", { Json(sid) })) members.insert(id);
	auto stmt = db.prepare("SELECT payload FROM spec_reconstructions WHERE project_id=? AND confirmed_version IS NULL ORDER BY id DESC LIMIT 50");
	stmt.bind_all(pid);
	std::vector<Json> rows;
	stmt.for_each([&](const db::Row& r) { rows.push_back(stored_proposal(r, 0)); });
	for (const Json& proposal : rows) {
		const Json& material = proposal.at("material");
		const Json* sprint = field(material, "sprintId");
		if (sprint && sprint->is_string() && *sprint == sid) return proposal;
		const Json* scope = field(proposal, "fragmentScope");
		if (!js_truthy(sprint) && scope && scope->is_array() && !scope->empty()) {
			bool all = true;
			for (const Json& id : *scope) all = all && id.is_string() && members.count(id.get<std::string>());
			if (all) return proposal;
		}
	}
	return Json();
}

Reply list_versions(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_sprints(db, ctx, pid);
	const auto raw = hono_query(ctx.raw_query, "offset");
	const double offset = raw ? lapilli::js_math::js_to_number(*raw) : 0;
	if (!std::isfinite(offset) || std::trunc(offset) != offset || offset < 0) throw AppError::bad_request("invalid_page");
	const Head head = read_spec_head(db, pid);
	auto stmt = db.prepare("SELECT id,version,kind,payload,created_at FROM spec_version_logs WHERE project_id=? ORDER BY revision DESC LIMIT 21 OFFSET ?");
	stmt.bind_text(1, pid);
	bind_number(stmt, 2, offset);
	Json logs = Json::array();
	stmt.for_each([&](const db::Row& r) {
		Json log = Json::object();
		log["id"] = std::string(r.text(0));
		log["version"] = std::string(r.text(1));
		log["kind"] = std::string(r.text(2));
		log["payload"] = lapilli::json::parse(r.text(3));
		log["created_at"] = std::string(r.text(4));
		logs.push_back(std::move(log));
	});
	const bool has_more = logs.size() > 20;
	if (has_more) logs.erase(logs.begin() + 20, logs.end());
	Json body = Json::object();
	body["head"] = head_json(head);
	body["version"] = version_label(head);
	body["canEdit"] = has_role(version_edit_roles(), role);
	body["hasMore"] = has_more;
	body["logs"] = std::move(logs);
	return json_reply(body);
}

zod::SchemaPtr reconstruction_schema() {
	using namespace zod;
	auto change = object({{"specId", nullable(string())},
						  {"domainId", string()->min(1)},
						  {"title", string()->trim()->min(1)->max(200)},
						  {"description", string()->trim()->min(1)->max(20000)},
						  {"fragmentIds", array(string(), 1, 500)},
						  {"rationale", string()->min(1)->max(2000)},
						  {"measurements", optional(spec_measurements_schema())},
						  {"contracts", optional(spec_contracts_schema())}})
					  ->strict();
	auto reasons = [](bool trim) {
		return array(
			object({{"fragmentId", string()}, {"reason", (trim ? string()->trim() : string())->min(1)->max(2000)}})->strict(),
			std::nullopt, 500);
	};
	return object({{"changes", array(change, std::nullopt, 100)},
				   {"deferred", reasons(false)},
				   {"rejected", optional(reasons(true))}})
		->strict();
}

Reply register_proposal(const AppContext& app, RequestContext& ctx, bool external) {
	using namespace zod;
	auto lease = open_db(app);
	auto pid = path_param(ctx, "pid");
	auto role = require_role(*lease, pid, all_roles());
	enforce_body_limit(ctx, external ? 4 * 1024 * 1024 : 32768);
	require_live_project(*lease, pid);
	require_edit(role, version_edit_roles());
	static const auto plan_schema = reconstruction_schema();
	Json data;
	if (external) {
		static const auto schema =
			object({{"fragmentIds", array(string()->min(1), 1, 500)}, {"plan", plan_schema}})->strict();
		data = parse_body(ctx, *schema, "invalid_reconstruction");
	} else if (!lapilli::text::js_trim(ctx.body).empty()) {
		auto body = request_json(ctx);
		static const auto scope = nullable(object({{"sprintId", string()->min(1)->max(64)}})->strict());
		if (!body || !safe_parse(*scope, &*body).success())
			throw AppError::bad_request("invalid_reconstruction_scope");
		data = *body;
		if (!data.is_null())
			read_sprint(*lease, pid, data.at("sprintId").get<std::string>());
	}
	static generation::Active active;
	generation::Guard guard(active, pid, "reconstruction_busy");
	auto material = reconstruction_material(*lease, pid, field(data, "sprintId"), field(data, "fragmentIds"));
	if (!external && material.at("fragments").empty())
		throw AppError::bad_request("no_pending_fragments");
	if (material.at("domains").empty() && (!external || !data.at("plan").at("changes").empty()))
		throw AppError::bad_request("domain_required");
	Json plan;
	if (external)
		plan = data.at("plan");
	else {
		auto input = lapilli::json::stringify(material);
		if (lapilli::text::js_length(input) > 180000)
			throw AppError("reconstruction_material_too_large", 413);
		const LlmSlot slot;
		lease.give_back();
		auto raw = generation::run(slot, generation::Mode::reconstruction, prompts::reconstruction + input, app);
		Json value;
		try {
			value = generation::extract(raw);
		} catch (const AppError&) {
			throw AppError("invalid_reconstruction_response", 502);
		}
		auto parsed = safe_parse(*plan_schema, &value);
		if (!parsed.success())
			throw AppError("invalid_reconstruction_response", 502);
		plan = *parsed.data;
		lease = open_db(app);
	}
	validate_reconstruction(material, plan);
	auto id = new_ulid();
	Json proposal = {{"id", id}, {"material", material}, {"plan", plan}, {"confirmedVersion", nullptr}};
	if (external)
		proposal["fragmentScope"] = data.at("fragmentIds");
	expect_affected(*lease,
					"INSERT INTO spec_reconstructions(id,project_id,payload) SELECT ?,id,?::jsonb FROM projects WHERE id=? "
					"AND deleted_at IS NULL",
					{id, lapilli::json::stringify(proposal), pid});
	return json_reply(Json{{"proposal", proposal}}, 201);
}

Reply pending_reconstruction(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_sprints(db, ctx, pid), version_edit_roles());
	Json body = Json::object();
	if (const auto sid = hono_query(ctx.raw_query, "sprintId")) {
		read_sprint(db, pid, *sid);
		body["proposal"] = sprint_proposal(db, pid, *sid);
		return json_reply(body);
	}
	auto stmt = db.prepare("SELECT payload FROM spec_reconstructions WHERE project_id=? AND confirmed_version IS NULL ORDER BY id DESC LIMIT 1");
	stmt.bind_all(pid);
	body["proposal"] = stmt.first([](const db::Row& r) { return stored_proposal(r, 0); }).value_or(Json());
	return json_reply(body);
}

//確定していない案。無ければ 404、確定済みなら 409
Json unconfirmed_proposal(Connection& db, const std::string& pid, const std::string& rid) {
	auto stmt = db.prepare("SELECT payload,confirmed_version FROM spec_reconstructions WHERE id=? AND project_id=?");
	stmt.bind_all(rid, pid);
	const auto row = stmt.first([](const db::Row& r) {
		return std::make_pair(stored_proposal(r, 0), r.optional_text(1));
	});
	if (!row) throw AppError::not_found("reconstruction_not_found");
	if (row->second && !row->second->empty()) throw AppError::conflict("reconstruction_already_confirmed");
	return row->first;
}

//案を番号で読む。確定した案も読める。資料は大きいので、part で変更だけ・資料だけを選べる
Reply get_reconstruction(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_sprints(db, ctx, pid), version_edit_roles());
	const auto part = hono_query(ctx.raw_query, "part");
	if (part && *part != "plan" && *part != "material") throw AppError::bad_request("invalid_part");
	auto stmt = db.prepare("SELECT payload,confirmed_version FROM spec_reconstructions WHERE id=? AND project_id=?");
	stmt.bind_all(path_param(ctx, "rid"), pid);
	auto proposal = stmt.first([](const db::Row& r) {
		Json stored = stored_proposal(r, 0);
		//保存した中身は、作った時の未確定のまま
		stored["confirmedVersion"] = r.is_null(1) ? Json() : Json(std::string(r.text(1)));
		return stored;
	});
	if (!proposal) throw AppError::not_found("reconstruction_not_found");
	if (part) proposal->erase(*part == "plan" ? "material" : "plan");
	return json_reply(Json{ { "proposal", std::move(*proposal) } });
}

Reply confirm_route(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_sprints(db, ctx, pid), version_edit_roles());
	const Json proposal = unconfirmed_proposal(db, pid, path_param(ctx, "rid"));
	const std::string version = confirm_reconstruction(db, pid, proposal, proposal.at("plan"), current_identity().user_id);
	return json_reply(Json{ { "version", version } });
}

const zod::Schema& decision_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "rejectedChanges", array(object({
			{ "index", number()->int_()->min(0) },
			{ "reason", string()->trim()->min(1)->max(2000) },
		})->strict(), std::nullopt, 100) },
	})->strict();
	return *schema;
}

Reply decide_route(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_sprints(db, ctx, pid), version_edit_roles());
	const Json decision = parse_body(ctx, decision_schema(), "invalid_reconstruction_decision");
	const Json proposal = unconfirmed_proposal(db, pid, path_param(ctx, "rid"));
	const Json plan = apply_decision(proposal.at("plan"), decision);
	validate_reconstruction(proposal.at("material"), plan);
	const std::string version = confirm_reconstruction(db, pid, proposal, plan, current_identity().user_id);
	return json_reply(Json{ { "version", version } });
}

const zod::Schema& release_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "expectedRevision", number()->int_()->min(0) },
		{ "note", string()->trim()->min(1)->max(2000) },
	})->strict();
	return *schema;
}

Reply release_route(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_sprints(db, ctx, pid), version_edit_roles());
	const auto body = request_json(ctx);
	const Json null_body(nullptr);
	const zod::Result parsed = zod::safe_parse(release_schema(), body ? &*body : &null_body);
	if (!parsed.success()) throw AppError::bad_request("release_note_required");
	const Head head = read_spec_head(db, pid);
	if (head.revision != parsed.data->at("expectedRevision").get<double>()) throw AppError::conflict("spec_version_conflict");
	const Json payload = Json{ { "note", parsed.data->at("note") }, { "actor", current_identity().user_id } };
	in_transaction(db, [&] {
		version_start(db, pid, head);
		version_finish(db, pid, head, "major", payload);
	});
	return json_reply(Json{ { "version", version_label(next_version(head, "major")) } });
}

}

Json load_reconstruction_material(Connection& db, const std::string& pid, const Json* sprint_id, const Json* fragment_ids) {
	return reconstruction_material(db, pid, sprint_id, fragment_ids);
}
Json load_spec_head(Connection& db, const std::string& pid) { return head_json(read_spec_head(db, pid)); }

std::vector<portus::RouteDef> fragment_core_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string fragments = "/api/projects/{pid}/spec-fragments";
	r.emplace_back("GET", fragments + "/cleanup-todo", [&app](RequestContext& ctx) { return fragments_cleanup_todo(app, ctx); });
	r.emplace_back("GET", fragments + "/counts", [&app](RequestContext& ctx) { return fragments_counts(app, ctx); });
	r.emplace_back("GET", fragments, [&app](RequestContext& ctx) { return list_fragments(app, ctx); });
	r.emplace_back("POST", fragments, [&app](RequestContext& ctx) { return create_fragment(app, ctx); });
	r.emplace_back("PATCH", fragments + "/{fid}/implementation", [&app](RequestContext& ctx) { return update_fragment_implementation(app, ctx); });
	const std::string sprints = "/api/projects/{pid}/spec-sprints";
	r.emplace_back("GET", sprints, [&app](RequestContext& ctx) { return list_sprints(app, ctx); });
	r.emplace_back("GET", sprints + "/unassigned", [&app](RequestContext& ctx) { return unassigned_fragments(app, ctx); });
	r.emplace_back("POST", sprints, [&app](RequestContext& ctx) { return create_sprint(app, ctx); });
	r.emplace_back("GET", sprints + "/{sid}", [&app](RequestContext& ctx) { return get_sprint(app, ctx); });
	r.emplace_back("POST", sprints + "/{sid}/fragments", [&app](RequestContext& ctx) { return add_sprint_fragments(app, ctx); });
	r.emplace_back("DELETE", sprints + "/{sid}/fragments/{fid}", [&app](RequestContext& ctx) { return remove_sprint_fragment(app, ctx); });
	const std::string versions = "/api/projects/{pid}/spec-versions";
	r.emplace_back("GET", versions, [&app](RequestContext& ctx) { return list_versions(app, ctx); });
	r.emplace_back("POST", versions + "/reconstructions",
				   [&app](RequestContext& ctx) { return register_proposal(app, ctx, false); });
	r.emplace_back("POST", versions + "/reconstructions/external",
				   [&app](RequestContext& ctx) { return register_proposal(app, ctx, true); });
	r.emplace_back("GET", versions + "/reconstructions",
				   [&app](RequestContext& ctx) { return pending_reconstruction(app, ctx); });
	r.emplace_back("GET", versions + "/reconstructions/{rid}", [&app](RequestContext& ctx) { return get_reconstruction(app, ctx); });
	r.emplace_back("POST", versions + "/reconstructions/{rid}/confirm", [&app](RequestContext& ctx) { return confirm_route(app, ctx); });
	r.emplace_back("POST", versions + "/reconstructions/{rid}/decide", [&app](RequestContext& ctx) { return decide_route(app, ctx); });
	r.emplace_back("POST", versions + "/releases", [&app](RequestContext& ctx) { return release_route(app, ctx); });
	return r;
}

}
