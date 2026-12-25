// Domain: reference-materials
//シーンの指摘: /api/projects/{pid}/feedback (server/src/routes/feedback.ts)。audit_log には書かない
#include "pf/areas/a09_references/routes.hpp"

#include "pf/areas/a09_references/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::references {

using namespace pf::http;
using portus::Reply;
using portus::RequestContext;

namespace {

//書ける役割 (spec/data/schema/feedback.md の「権限」)
const std::vector<std::string>& write_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer", "programmer", "reviewer" };
	return roles;
}

//pid の指摘。別の project の物は無いものとして 404 にする
Json require_feedback(db::Connection& db, const std::string& pid, const std::string& fid) {
	auto stmt = db.prepare(db::select_from(db::object_feedback()) + " WHERE (\"id\" = ? AND \"project_id\" = ?) LIMIT ?");
	stmt.bind_all(fid, pid, 1);
	auto row = stmt.first([](const db::Row& r) { return db::read_row(r, db::object_feedback()); });
	if (!row) throw AppError::not_found();
	return std::move(*row);
}

//指す先 (画面・物・配置) が同じ project にあるか
void require_targets(db::Connection& db, const std::string& pid, const Json& data) {
	for (const auto& [key, sql] : {
			std::pair("layout_id", "SELECT 1 FROM \"layouts\" WHERE \"id\" = ? AND \"project_id\" = ?"),
			std::pair("object_id", "SELECT 1 FROM \"objects\" WHERE \"id\" = ? AND \"project_id\" = ?"),
			std::pair("layout_object_id", "SELECT 1 FROM \"layout_objects\" p JOIN \"layouts\" l ON l.\"id\" = p.\"layout_id\" WHERE p.\"id\" = ? AND l.\"project_id\" = ?") }) {
		const Json* id = routes::field(data, key);
		if (!id || id->is_null()) continue;
		auto stmt = db.prepare(sql);
		stmt.bind_all(id->get<std::string>(), pid);
		if (!stmt.first([](const db::Row&) { return true; })) throw AppError::bad_request("feedback_target_not_in_project");
	}
}

//owner と planner は全部、書いた人は閉じること以外、programmer は開いたままの状態の変更だけ
void require_update(const std::string& role, const Json& feedback, const Json& data) {
	if (role == "owner" || role == "planner") return;
	const Json* state = routes::field(data, "state");
	const bool closes = state && (*state == "resolved" || *state == "wont-fix");
	const bool only_state = state && data.size() == 1;
	const bool author = feedback.at("createdBy") == Json(current_identity().user_id);
	if (closes || !(author || (role == "programmer" && only_state))) throw AppError::forbidden("role_required");
}

zod::SchemaPtr numbers(double length) { return zod::array(zod::number(), std::nullopt, std::nullopt, length); }
zod::SchemaPtr priority_schema() { return zod::enum_({ "low", "medium", "high", "critical" }); }
zod::SchemaPtr category_schema() { return zod::enum_({ "bug", "feature", "improvement", "question", "spec-clarification" }); }

const zod::Schema& create_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "layout_id", nullish(string()) },
		{ "object_id", nullish(string()) },
		{ "layout_object_id", nullish(string()) },
		{ "scene_path", nullish(string()) },
		{ "world_position", nullish(numbers(3)) },
		{ "screen_position", nullish(numbers(2)) },
		{ "title", string()->min(1)->max(200) },
		{ "body", nullish(string()->max(20000)) },
		{ "priority", optional(priority_schema()) },
		{ "category", optional(category_schema()) },
		{ "labels", optional(array(string())) },
	});
	return *schema;
}

const zod::Schema& update_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "title", optional(string()->min(1)->max(200)) },
		{ "body", nullish(string()->max(20000)) },
		{ "priority", optional(priority_schema()) },
		{ "category", optional(category_schema()) },
		{ "state", optional(enum_({ "open", "in-progress", "resolved", "wont-fix" })) },
		{ "labels", optional(array(string())) },
		{ "assignee_user_id", nullish(string()) },
	});
	return *schema;
}

const zod::Schema& comment_schema() {
	using namespace zod;
	static const auto schema = object({ { "body", string()->min(1)->max(20000) } });
	return *schema;
}

Reply list_feedback(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	require_role(*lease, path_param(ctx, "pid"), all_roles());
	const Page page = parse_pagination(ctx);
	std::string where = "\"project_id\" = ?";
	std::vector<std::string> values = { path_param(ctx, "pid") };
	for (const auto& [name, column] : { std::pair("layout", "layout_id"), std::pair("object", "object_id"),
			 std::pair("layout_object", "layout_object_id"), std::pair("state", "state") }) {
		std::string value = query_param(ctx, name);
		if (value.empty()) continue;
		where += std::string(" AND \"") + column + "\" = ?";
		values.push_back(std::move(value));
	}
	auto count = lease->prepare("SELECT count(*)::int FROM \"object_feedback\" WHERE (" + where + ")");
	for (std::size_t n = 0; n < values.size(); ++n) count.bind_text(static_cast<int>(n + 1), values[n]);
	const int total = count.first([](const db::Row& row) { return std::stoi(std::string(row.text(0))); }).value_or(0);
	auto stmt = lease->prepare(db::select_from(db::object_feedback()) + " WHERE (" + where + ") ORDER BY \"created_at\" DESC, \"id\" DESC LIMIT ? OFFSET ?");
	int i = 1;
	for (auto& value : values) stmt.bind_text(i++, std::move(value));
	bind_number(stmt, i++, page.limit);
	bind_number(stmt, i++, page.offset);
	Json items = Json::array();
	stmt.for_each([&](const db::Row& row) { items.push_back(db::read_row(row, db::object_feedback())); });
	return json_reply(Json{ { "items", std::move(items) }, { "total", total }, { "limit", page.limit }, { "offset", page.offset } });
}

Reply get_feedback(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid"), fid = path_param(ctx, "fid");
	require_role(*lease, pid, all_roles());
	Json row = require_feedback(*lease, pid, fid);
	auto stmt = lease->prepare(db::select_from(db::feedback_comments()) + " WHERE \"feedback_id\" = ? ORDER BY \"created_at\" ASC");
	stmt.bind_all(fid);
	Json comments = Json::array();
	stmt.for_each([&](const db::Row& r) { comments.push_back(db::read_row(r, db::feedback_comments())); });
	return json_reply(Json{ { "feedback", std::move(row) }, { "comments", std::move(comments) } });
}

Reply create_feedback(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, write_roles());
	const Json data = routes::parse_body(ctx, create_schema(), "bad_body");
	require_targets(*lease, pid, data);
	const std::string fid = new_ulid();
	auto insert = lease->prepare("INSERT INTO \"object_feedback\" (\"id\", \"project_id\", \"layout_id\", \"object_id\", \"layout_object_id\", "
		"\"scene_path\", \"world_position\", \"screen_position\", \"title\", \"body\", \"priority\", \"category\", \"labels\", \"created_by\") "
		"VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
	insert.bind_text(1, fid);
	insert.bind_text(2, pid);
	bind_prepared(insert, 3, value_or(data, "layout_id", nullptr));
	bind_prepared(insert, 4, value_or(data, "object_id", nullptr));
	bind_prepared(insert, 5, value_or(data, "layout_object_id", nullptr));
	bind_prepared(insert, 6, value_or(data, "scene_path", nullptr));
	bind_jsonb(insert, 7, value_or(data, "world_position", nullptr));
	bind_jsonb(insert, 8, value_or(data, "screen_position", nullptr));
	bind_prepared(insert, 9, data.at("title"));
	bind_prepared(insert, 10, value_or(data, "body", nullptr));
	bind_prepared(insert, 11, value_or(data, "priority", "medium"));
	bind_prepared(insert, 12, value_or(data, "category", "question"));
	bind_jsonb(insert, 13, value_or(data, "labels", Json::array()));
	insert.bind_text(14, current_identity().user_id);
	insert.run();
	return json_reply(wrapped("feedback", select_by_id(*lease, db::object_feedback(), fid)), 201);
}

Reply update_feedback(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid"), fid = path_param(ctx, "fid");
	const std::string role = require_role(*lease, pid, write_roles());
	const Json data = routes::parse_body(ctx, update_schema(), "bad_body");
	require_update(role, require_feedback(*lease, pid, fid), data);
	std::string set = "\"updated_at\" = ?";
	std::vector<Json> values = { now_timestamp() };
	for (const char* key : { "title", "body", "priority", "category", "assignee_user_id", "state" }) {
		if (!data.contains(key)) continue;
		set += std::string(", \"") + key + "\" = ?";
		values.push_back(data.at(key));
	}
	if (data.contains("labels")) {
		set += ", \"labels\" = ?";
		values.push_back(lapilli::json::stringify(data.at("labels")));
	}
	if (data.contains("state")) {
		//終わりの状態にしたら時刻を入れ、ほかへ変えたら消す
		const std::string state = data.at("state").get<std::string>();
		set += ", \"resolved_at\" = ?";
		values.push_back(state == "resolved" || state == "wont-fix" ? Json(now_timestamp()) : Json(nullptr));
	}
	auto update = lease->prepare("UPDATE \"object_feedback\" SET " + set + " WHERE (\"id\" = ? AND \"project_id\" = ?)");
	int i = 1;
	for (const Json& value : values) bind_prepared(update, i++, value);
	update.bind_text(i++, fid);
	update.bind_text(i, pid);
	update.run();
	auto row = select_by_id(*lease, db::object_feedback(), fid);
	if (!row) throw AppError::not_found();
	return json_reply(wrapped("feedback", std::move(row)));
}

Reply add_comment(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid"), fid = path_param(ctx, "fid");
	require_role(*lease, pid, write_roles());
	const Json data = routes::parse_body(ctx, comment_schema(), "bad_body");
	require_feedback(*lease, pid, fid);
	const std::string id = new_ulid();
	const Identity& actor = current_identity();
	auto insert = lease->prepare("INSERT INTO \"feedback_comments\" (\"id\", \"feedback_id\", \"user_id\", \"display_name\", \"body\") VALUES (?, ?, ?, ?, ?)");
	insert.bind_text(1, id);
	insert.bind_text(2, fid);
	insert.bind_text(3, actor.user_id);
	bind_prepared(insert, 4, actor.display_name ? Json(*actor.display_name) : Json(nullptr));
	bind_prepared(insert, 5, data.at("body"));
	insert.run();
	return json_reply(wrapped("comment", select_by_id(*lease, db::feedback_comments(), id)), 201);
}

}

void add_feedback_routes(std::vector<portus::RouteDef>& r, const AppContext& app) {
	const std::string base = "/api/projects/{pid}/feedback";
	r.emplace_back("GET", base, [&app](RequestContext& ctx) { return list_feedback(app, ctx); });
	r.emplace_back("POST", base, [&app](RequestContext& ctx) { return create_feedback(app, ctx); });
	r.emplace_back("GET", base + "/{fid}", [&app](RequestContext& ctx) { return get_feedback(app, ctx); });
	r.emplace_back("PATCH", base + "/{fid}", [&app](RequestContext& ctx) { return update_feedback(app, ctx); });
	r.emplace_back("POST", base + "/{fid}/comments", [&app](RequestContext& ctx) { return add_comment(app, ctx); });
}

}
