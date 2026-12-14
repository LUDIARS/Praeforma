#include "pf/routes/fragment_core.hpp"

#include <cmath>
#include <map>
#include <set>

#include "lapilli/text.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

//--- 共通 ---

//BEGIN … COMMIT。投げたら ROLLBACK して投げ直す (db/spec-version-store.ts の versionBatch)
template <class F>
void in_transaction(Connection& db, F&& body) {
	db.exec("BEGIN");
	try {
		body();
		db.exec("COMMIT");
	} catch (...) {
		try {
			db.exec("ROLLBACK");
		} catch (...) {
		}
		throw;
	}
}

//Number(text ?? 0): pg は COUNT・SUM を文字列で返す。SUM は 0 行なら null
double number_or_zero(const db::Row& row, int index) {
	const auto v = row.optional_text(index);
	return v ? std::stod(std::string(*v)) : 0;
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
	const std::string actor = local_identity().user_id;
	auto insert = db.prepare("INSERT INTO \"spec_fragments\" (\"id\", \"project_id\", \"content\", \"source\", \"source_event_id\", "
		"\"created_by\", \"created_at\", \"implementation_state\", \"implementation_evidence\", \"implementation_updated_by\", "
		"\"implementation_updated_at\", \"revision\") VALUES (?, ?, ?, ?, ?, ?, default, default, default, default, default, default) "
		"ON CONFLICT (\"project_id\",\"source\",\"source_event_id\") DO NOTHING RETURNING " + column_list(db::spec_fragments()));
	insert.bind_all(new_ulid(), pid, content, source, event, actor);
	if (const auto fragment = insert.first([](const db::Row& row) { return fragment_row(row); })) {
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
		local_identity().user_id, now_timestamp());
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
	const std::string actor = local_identity().user_id;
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
		in_transaction(db, [&] { link_fragments(db, pid, sid, ids, local_identity().user_id, at); });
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

}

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
	return r;
}

}
