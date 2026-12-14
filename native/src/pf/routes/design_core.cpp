#include "pf/routes/design_core.hpp"

#include <algorithm>
#include <cmath>

#include "lapilli/js_math.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/zod/zod.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

//本文を読んで検査する。だめなら 400 code (detail は error.flatten())
Json parse_body(const RequestContext& ctx, const zod::Schema& schema, const std::string& code) {
	const auto body = request_json(ctx);
	const Json null_body(nullptr);
	const zod::Result r = zod::safe_parse(schema, body ? &*body : &null_body);
	if (!r.success()) throw AppError::bad_request(code, r.flatten());
	return *r.data;
}

const Json* field(const Json& data, const char* key) {
	const auto it = data.find(key);
	return it == data.end() ? nullptr : &*it;
}

bool in(const std::vector<std::string>& roles, const std::string& role) {
	return std::find(roles.begin(), roles.end(), role) != roles.end();
}

//requireRole(EDIT) を、前の requireRole で読んだ役割で判定する
void require_edit(const std::string& role, const std::vector<std::string>& allowed) {
	if (!in(allowed, role)) throw AppError::forbidden("role_required");
}

///^[^\r\n]*$/ (m フラグ無し)
bool single_line(const std::string& text) { return text.find_first_of("\r\n") == std::string::npos; }

void require_live_project(Connection& db, const std::string& pid) {
	auto stmt = db.prepare("SELECT \"id\" FROM \"projects\" WHERE (\"projects\".\"id\" = ? AND \"projects\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(pid, 1);
	if (!stmt.first([](const db::Row&) { return true; })) throw AppError::not_found("project_not_found");
}

//--- プロジェクトの制約 (routes/project-constraints.ts、shared/project-constraint.ts) ---

const std::vector<std::string>& constraint_kinds() {
	static const std::vector<std::string> kinds = { "planning", "technical", "other" };
	return kinds;
}
constexpr double kConstraintTitleMax = 80, kConstraintDetailMax = 4000, kConstraintsPerProject = 200;

const std::vector<std::string>& constraint_edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer" };
	return roles;
}

zod::ObjectSchema::Shape constraint_fields() {
	using namespace zod;
	return {
		{ "kind", enum_(constraint_kinds()) },
		{ "title", string()->trim()->min(1)->max(kConstraintTitleMax)->regex(single_line) },
		{ "detail", default_(string()->trim()->max(kConstraintDetailMax), "") },
	};
}

const zod::Schema& constraint_create_schema() {
	static const auto schema = zod::object(constraint_fields())->strict();
	return *schema;
}

const zod::Schema& constraint_update_schema() {
	static const auto schema = [] {
		auto shape = constraint_fields();
		shape.emplace_back("expectedRevision", zod::number()->int_()->min(1)->max(2'147'483'646));
		return zod::object(shape)->strict();
	}();
	return *schema;
}

//toConstraint: 行から応答の形へ
Json to_constraint(const Json& row) {
	Json out = Json::object();
	for (const char* key : { "id", "kind", "title", "detail", "revision", "createdAt", "updatedAt" }) out[key] = row.at(key);
	return out;
}

std::optional<Json> select_constraint(Connection& db, const std::string& id) {
	auto stmt = db.prepare(db::select_from(db::project_constraints()) + " WHERE \"project_constraints\".\"id\" = ? LIMIT ?");
	stmt.bind_all(id, 1);
	return stmt.first([](const db::Row& row) { return db::read_row(row, db::project_constraints()); });
}

//0 件更新の理由を分ける: 別プロジェクト・存在しないなら 404、版が違うなら 409
AppError missing_or_conflict(Connection& db, const std::string& pid, const std::string& id) {
	auto stmt = db.prepare("SELECT \"id\" FROM \"project_constraints\" WHERE (\"project_constraints\".\"id\" = ? AND "
		"\"project_constraints\".\"project_id\" = ?) LIMIT ?");
	stmt.bind_all(id, pid, 1);
	return stmt.first([](const db::Row&) { return true; }) ? AppError::conflict("constraint_revision_conflict")
														   : AppError::not_found("constraint_not_found");
}

//router.use('*', requireAuth, requireRole(VIEW)) と project の存在確認。役割を返す
std::string enter_constraints(Connection& db, const std::string& pid) {
	const std::string role = require_role(db, pid, all_roles());
	require_live_project(db, pid);
	return role;
}

Reply list_constraints(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_constraints(db, pid);
	auto stmt = db.prepare(db::select_from(db::project_constraints()) + " WHERE \"project_constraints\".\"project_id\" = ? "
		"ORDER BY \"project_constraints\".\"created_at\" asc, \"project_constraints\".\"id\" asc");
	stmt.bind_all(pid);
	std::vector<Json> rows;
	stmt.for_each([&](const db::Row& row) { rows.push_back(to_constraint(db::read_row(row, db::project_constraints()))); });
	//種類 (企画 → 技術 → 運用・その他) ごとにまとめ、種類の中は作った順 (Array.prototype.sort は安定)
	const auto order = [](const Json& c) {
		const auto& kinds = constraint_kinds();
		return std::find(kinds.begin(), kinds.end(), c.at("kind").get<std::string>()) - kinds.begin();
	};
	std::stable_sort(rows.begin(), rows.end(), [&](const Json& a, const Json& b) { return order(a) < order(b); });
	Json items = Json::array();
	for (Json& row : rows) items.push_back(std::move(row));
	Json body = Json::object();
	body["canEdit"] = in(constraint_edit_roles(), role);
	body["items"] = std::move(items);
	return json_reply(body);
}

Reply create_constraint(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_constraints(db, pid), constraint_edit_roles());
	const Json data = parse_body(ctx, constraint_create_schema(), "invalid_constraint");
	{
		auto stmt = db.prepare("SELECT count(*) FROM \"project_constraints\" WHERE \"project_constraints\".\"project_id\" = ?");
		stmt.bind_all(pid);
		const auto n = stmt.first([](const db::Row& row) { return std::stod(std::string(row.text(0))); });
		if (n.value_or(0) >= kConstraintsPerProject) throw AppError("constraint_limit_reached", 422);
	}
	const std::string id = new_ulid();
	const std::string now = now_timestamp();
	auto insert = db.prepare("INSERT INTO \"project_constraints\" (\"id\", \"project_id\", \"kind\", \"title\", \"detail\", \"revision\", "
		"\"created_by\", \"created_at\", \"updated_at\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
	insert.bind_all(id, pid, data.at("kind").get<std::string>(), data.at("title").get<std::string>(), data.at("detail").get<std::string>());
	insert.bind_int64(6, 1);
	insert.bind_text(7, local_identity().user_id);
	insert.bind_text(8, now);
	insert.bind_text(9, now);
	insert.run();
	const Json row = select_constraint(db, id).value();
	record_audit(db, { pid, "project_constraint.create", "project_constraint", id, Json{ { "kind", row.at("kind") } } });
	return json_reply(Json{ { "constraint", to_constraint(row) } }, 201);
}

Reply update_constraint(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_constraints(db, pid), constraint_edit_roles());
	const Json data = parse_body(ctx, constraint_update_schema(), "invalid_constraint");
	const std::string id = path_param(ctx, "id");
	const auto expected = data.at("expectedRevision").get<std::int64_t>();
	auto update = db.prepare("UPDATE \"project_constraints\" SET \"kind\" = ?, \"title\" = ?, \"detail\" = ?, \"revision\" = ?, \"updated_at\" = ? "
		"WHERE (\"project_constraints\".\"id\" = ? AND \"project_constraints\".\"project_id\" = ? AND \"project_constraints\".\"revision\" = ?) "
		"RETURNING \"id\"");
	update.bind_all(data.at("kind").get<std::string>(), data.at("title").get<std::string>(), data.at("detail").get<std::string>());
	update.bind_int64(4, expected + 1);
	update.bind_text(5, now_timestamp());
	update.bind_text(6, id);
	update.bind_text(7, pid);
	update.bind_int64(8, expected);
	if (!update.first([](const db::Row&) { return true; })) throw missing_or_conflict(db, pid, id);
	const Json row = select_constraint(db, id).value();
	record_audit(db, { pid, "project_constraint.update", "project_constraint", id,
		Json{ { "revision", row.at("revision") }, { "kind", row.at("kind") } } });
	return json_reply(Json{ { "constraint", to_constraint(row) } });
}

Reply delete_constraint(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_constraints(db, pid), constraint_edit_roles());
	//Number(c.req.query('expectedRevision')): 無ければ NaN
	const auto raw = hono_query(ctx.raw_query, "expectedRevision");
	const double expected = raw ? lapilli::js_math::js_to_number(*raw) : std::nan("");
	if (!std::isfinite(expected) || std::trunc(expected) != expected || expected < 1) throw AppError::bad_request("expected_revision_required");
	const std::string id = path_param(ctx, "id");
	auto del = db.prepare("DELETE FROM \"project_constraints\" WHERE (\"project_constraints\".\"id\" = ? AND "
		"\"project_constraints\".\"project_id\" = ? AND \"project_constraints\".\"revision\" = ?) RETURNING \"id\"");
	del.bind_all(id, pid);
	bind_number(del, 3, expected);
	std::size_t deleted = 0;
	del.for_each([&](const db::Row&) { ++deleted; });
	if (deleted != 1) throw missing_or_conflict(db, pid, id);
	record_audit(db, { pid, "project_constraint.delete", "project_constraint", id, Json{ { "revision", Json(static_cast<std::int64_t>(expected)) } } });
	return json_reply(Json{ { "deleted", true } });
}

//--- UX/Goal (routes/project-ux-goal.ts、shared/catchcopy.ts) ---

constexpr double kCatchcopyMax = 80;

const std::vector<std::string>& ux_goal_edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer" };
	return roles;
}

const zod::Schema& ux_goal_schema() {
	using namespace zod;
	static const auto schema = [] {
		const auto text = string()->max(20'000);
		return object({
			{ "experience", text },
			{ "design", text },
			{ "goal", text },
			{ "story", optional(text) },
			{ "emotions", optional(text) },
			{ "catchcopy", optional(string()->trim()->max(kCatchcopyMax)->regex(single_line, "catchcopy_single_line")) },
			{ "target", optional(text) },
			{ "expectedRevision", number()->int_()->min(0)->max(2'147'483'646) },
		})->strict();
	}();
	return *schema;
}

//select(fields): キーの並びは fields の定義順
std::optional<Json> select_ux_goal(Connection& db, const std::string& pid) {
	auto stmt = db.prepare("SELECT \"ux_experience\", \"ux_design\", \"ux_goal\", \"ux_story\", \"ux_emotions\", \"ux_catchcopy\", "
		"\"ux_catchcopy_origin\", \"ux_target\", \"ux_goal_revision\" FROM \"projects\" "
		"WHERE (\"projects\".\"id\" = ? AND \"projects\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(pid, 1);
	return stmt.first([](const db::Row& row) {
		static const db::Table shape{ "projects", {
			{ "experience", "ux_experience", db::ColumnKind::text },
			{ "design", "ux_design", db::ColumnKind::text },
			{ "goal", "ux_goal", db::ColumnKind::text },
			{ "story", "ux_story", db::ColumnKind::text },
			{ "emotions", "ux_emotions", db::ColumnKind::text },
			{ "catchcopy", "ux_catchcopy", db::ColumnKind::text },
			{ "catchcopyOrigin", "ux_catchcopy_origin", db::ColumnKind::text },
			{ "target", "ux_target", db::ColumnKind::text },
			{ "revision", "ux_goal_revision", db::ColumnKind::integer },
		} };
		return db::read_row(row, shape);
	});
}

Reply get_ux_goal(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, all_roles());
	const auto definition = select_ux_goal(db, pid);
	if (!definition) throw AppError::not_found("project_not_found");
	return json_reply(Json{ { "definition", *definition } });
}

Reply put_ux_goal(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, ux_goal_edit_roles());
	const Json data = parse_body(ctx, ux_goal_schema(), "bad_body");

	std::string set = "\"ux_experience\" = ?, \"ux_design\" = ?, \"ux_goal\" = ?";
	std::vector<std::string> values = { data.at("experience").get<std::string>(), data.at("design").get<std::string>(),
		data.at("goal").get<std::string>() };
	for (const auto& [key, column] : { std::pair{ "story", "ux_story" }, { "emotions", "ux_emotions" }, { "target", "ux_target" } }) {
		if (const Json* v = field(data, key)) {
			set += std::string(", \"") + column + "\" = ?";
			values.push_back(v->get<std::string>());
		}
	}
	if (const Json* catchcopy = field(data, "catchcopy")) {
		//nextCatchcopyOrigin: 文言が変わらなければ元の origin、変われば human、空にしたら空
		auto stmt = db.prepare("SELECT \"ux_catchcopy\", \"ux_catchcopy_origin\" FROM \"projects\" "
			"WHERE (\"projects\".\"id\" = ? AND \"projects\".\"deleted_at\" IS NULL) LIMIT ?");
		stmt.bind_all(pid, 1);
		const auto before = stmt.first([](const db::Row& row) {
			return std::pair{ std::string(row.text(0)), std::string(row.text(1)) };
		});
		if (!before) throw AppError::not_found("project_not_found");
		const std::string text = catchcopy->get<std::string>();
		const std::string origin = text == before->first ? before->second : text.empty() ? "" : "human";
		set += ", \"ux_catchcopy\" = ?, \"ux_catchcopy_origin\" = ?";
		values.push_back(text);
		values.push_back(origin);
	}
	const auto expected = data.at("expectedRevision").get<std::int64_t>();
	auto update = db.prepare("UPDATE \"projects\" SET " + set + ", \"ux_goal_revision\" = ?, \"updated_at\" = ? "
		"WHERE (\"projects\".\"id\" = ? AND \"projects\".\"deleted_at\" IS NULL AND \"projects\".\"ux_goal_revision\" = ?) RETURNING \"id\"");
	int i = 1;
	for (const std::string& v : values) update.bind_text(i++, v);
	update.bind_int64(i++, expected + 1);
	update.bind_text(i++, now_timestamp());
	update.bind_text(i++, pid);
	update.bind_int64(i++, expected);
	if (!update.first([](const db::Row&) { return true; })) {
		//版不一致と「プロジェクトが無い/削除済み」は同じ 0 件更新になるので、ここで区別する
		require_live_project(db, pid);
		throw AppError::conflict("ux_goal_revision_conflict");
	}
	const Json definition = select_ux_goal(db, pid).value();
	record_audit(db, { pid, "project.ux_goal.update", "project", pid, Json{ { "revision", definition.at("revision") } } });
	return json_reply(Json{ { "definition", definition } });
}

}

std::vector<portus::RouteDef> design_core_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string base = "/api/projects/{pid}";
	r.emplace_back("GET", base + "/constraints", [&app](RequestContext& ctx) { return list_constraints(app, ctx); });
	r.emplace_back("POST", base + "/constraints", [&app](RequestContext& ctx) { return create_constraint(app, ctx); });
	r.emplace_back("PUT", base + "/constraints/{id}", [&app](RequestContext& ctx) { return update_constraint(app, ctx); });
	r.emplace_back("DELETE", base + "/constraints/{id}", [&app](RequestContext& ctx) { return delete_constraint(app, ctx); });
	r.emplace_back("GET", base + "/ux-goal", [&app](RequestContext& ctx) { return get_ux_goal(app, ctx); });
	r.emplace_back("PUT", base + "/ux-goal", [&app](RequestContext& ctx) { return put_ux_goal(app, ctx); });
	return r;
}

}
