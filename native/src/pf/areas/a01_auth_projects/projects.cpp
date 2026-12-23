#include "pf/areas/a01_auth_projects/projects.hpp"

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::areas::a01 {

using lapilli::Json;
using pf::db::Connection;
using pf::routes::field;
using pf::routes::parse_body;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

const std::vector<std::string>& owner_only() {
	static const std::vector<std::string> roles = { "owner" };
	return roles;
}

zod::SchemaPtr create_schema() {
	static const auto schema = zod::object({
		{ "name", zod::string()->min(1)->max(200) },
		{ "description", zod::nullish(zod::string()->max(2000)) },
		{ "org_id", zod::string()->min(1) },
		{ "platforms", zod::optional(zod::array(zod::string())) },
	});
	return schema;
}

zod::SchemaPtr update_schema() {
	static const auto schema = zod::object({
		{ "name", zod::optional(zod::string()->min(1)->max(200)) },
		{ "description", zod::nullish(zod::string()->max(2000)) },
		{ "platforms", zod::optional(zod::array(zod::string())) },
		{ "default_layout_id", zod::nullish(zod::string()) },
		{ "anatomia_repo", zod::nullish(zod::string()->regex(is_anatomia_repo)) },
	});
	return schema;
}

zod::SchemaPtr add_member_schema() {
	static const auto schema = zod::object({
		{ "user_id", zod::string()->min(1) },
		{ "role", zod::enum_(all_roles()) },
		{ "display_name", zod::nullish(zod::string()->max(200)) },
	});
	return schema;
}

zod::SchemaPtr update_member_schema() {
	static const auto schema = zod::object({ { "role", zod::enum_(all_roles()) } });
	return schema;
}

//仮 (統合担当へ依頼中): db::Statement は値を C 文字列で渡すので、NUL の後ろが黙って落ちる。Node 版は Postgres が拒んで 500 になる。
//  pg.cpp の Statement::set が NUL を拒むようになったら、この関数を消す
const std::string& db_text(const std::string& value) {
	if (value.find('\0') != std::string::npos) throw std::runtime_error("invalid byte sequence for encoding \"UTF8\": 0x00");
	return value;
}
std::string db_param(const RequestContext& ctx, std::string_view name) { return db_text(path_param(ctx, name)); }

//文字列か null (無いのも null) を列に渡す
void bind_nullable(db::Statement& stmt, int index, const Json* value) {
	if (value && value->is_string()) stmt.bind_text(index, db_text(value->get<std::string>()));
	else stmt.bind_null(index);
}

//{ <key>: row }。行が無ければ JSON.stringify が undefined のキーを落とすので {}
Reply row_reply(const char* key, const std::optional<Json>& row, int status = 200) {
	Json body = Json::object();
	if (row) body[key] = *row;
	return json_reply(body, status);
}

std::optional<Json> select_project(Connection& db, const std::string& pid) {
	auto stmt = db.prepare(db::select_from(db::projects()) + " WHERE \"projects\".\"id\" = ? LIMIT ?");
	stmt.bind_all(pid, 1);
	return stmt.first([](const db::Row& row) { return db::read_row(row, db::projects()); });
}

std::optional<Json> select_member(Connection& db, const std::string& mid) {
	auto stmt = db.prepare(db::select_from(db::project_members()) + " WHERE \"project_members\".\"id\" = ? LIMIT ?");
	stmt.bind_all(mid, 1);
	return stmt.first([](const db::Row& row) { return db::read_row(row, db::project_members()); });
}

//変更前のメンバー。URL の project のものでなければ 404
struct MemberBefore {
	std::string user_id;
	std::string role;
};
MemberBefore require_member(Connection& db, const std::string& pid, const std::string& mid) {
	auto stmt = db.prepare("SELECT \"user_id\", \"role\" FROM \"project_members\" "
		"WHERE (\"project_members\".\"id\" = ? AND \"project_members\".\"project_id\" = ?) LIMIT ?");
	stmt.bind_all(mid, pid, 1);
	auto row = stmt.first([](const db::Row& r) { return MemberBefore{ std::string(r.text(0)), std::string(r.text(1)) }; });
	if (!row) throw AppError::not_found();
	return std::move(*row);
}

void insert_member(Connection& db, const std::string& mid, const std::string& pid, const std::string& user_id,
                   const std::string& role, const std::optional<std::string>& display_name) {
	auto stmt = db.prepare("INSERT INTO \"project_members\" (\"id\", \"project_id\", \"user_id\", \"role\", \"display_name\") VALUES (?, ?, ?, ?, ?)");
	stmt.bind_all(mid, pid, user_id, role);
	if (display_name) stmt.bind_text(5, db_text(*display_name));
	else stmt.bind_null(5);
	stmt.run();
}

//POST /api/projects: 認証済みなら誰でも作れ、owner のメンバーになる。role は見ない
//  Node 版と同じくトランザクションにしない (project → members → audit → 読み直し)
Reply create_project(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const Json data = parse_body(ctx, *create_schema(), "bad_body");
	const Identity& id = current_identity();
	const std::string pid = new_ulid();
	const Json* platforms = field(data, "platforms");
	auto insert = db.prepare("INSERT INTO \"projects\" (\"id\", \"name\", \"description\", \"org_id\", \"owner_user_id\", \"platforms\") VALUES (?, ?, ?, ?, ?, ?)");
	insert.bind_text(1, pid);
	insert.bind_text(2, db_text(data.at("name").get<std::string>()));
	bind_nullable(insert, 3, field(data, "description"));
	insert.bind_text(4, db_text(data.at("org_id").get<std::string>()));
	insert.bind_text(5, id.user_id);
	insert.bind_text(6, lapilli::json::stringify(platforms ? *platforms : Json::array({ "web" })));
	insert.run();
	insert_member(db, new_ulid(), pid, id.user_id, "owner", id.display_name);
	record_audit(db, { pid, "project.create", "project", pid, Json{ { "name", data.at("name") }, { "org_id", data.at("org_id") } } });
	return row_reply("project", select_project(db, pid), 201);
}

//PATCH /api/projects/{pid}: 削除済みでも owner なら変えられる (Node 版と同じ)
Reply update_project(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = db_param(ctx, "pid");
	require_role(db, pid, owner_only());
	const Json data = parse_body(ctx, *update_schema(), "bad_body");

	std::string set = "\"updated_at\" = ?";
	std::vector<const Json*> values;
	for (const char* column : { "name", "description", "platforms", "default_layout_id", "anatomia_repo" }) {
		const Json* v = field(data, column);
		if (!v) continue;
		set += std::string(", \"") + column + "\" = ?";
		values.push_back(v);
	}
	auto update = db.prepare("UPDATE \"projects\" SET " + set + " WHERE \"projects\".\"id\" = ?");
	int i = 1;
	update.bind_text(i++, now_timestamp());
	for (const Json* v : values) {
		if (v->is_array()) update.bind_text(i++, lapilli::json::stringify(*v));	//platforms (jsonb)
		else bind_nullable(update, i++, v);
	}
	update.bind_text(i++, pid);
	update.run();
	record_audit(db, { pid, "project.update", "project", pid, data });
	return row_reply("project", select_project(db, pid));
}

//DELETE /api/projects/{pid}: 削除の印を付けるだけ。もう一度呼べば印の時刻が新しくなる
Reply delete_project(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = db_param(ctx, "pid");
	require_role(db, pid, owner_only());
	const std::string now = now_timestamp();
	auto stmt = db.prepare("UPDATE \"projects\" SET \"updated_at\" = ?, \"deleted_at\" = ? WHERE \"projects\".\"id\" = ?");
	stmt.bind_all(now, now, pid);
	stmt.run();
	record_audit(db, { pid, "project.delete", "project", pid, std::nullopt });
	return json_reply(Json{ { "ok", true } });
}

Reply add_member(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = db_param(ctx, "pid");
	require_role(db, pid, owner_only());
	const Json data = parse_body(ctx, *add_member_schema(), "bad_body");
	const std::string user_id = db_text(data.at("user_id").get<std::string>());
	auto existing = db.prepare("SELECT \"id\" FROM \"project_members\" WHERE (\"project_members\".\"project_id\" = ? AND \"project_members\".\"user_id\" = ?) LIMIT ?");
	existing.bind_all(pid, user_id, 1);
	if (existing.first([](const db::Row&) { return true; })) throw AppError::conflict("member_already_exists");

	const std::string mid = new_ulid();
	const Json* display_name = field(data, "display_name");
	insert_member(db, mid, pid, user_id, data.at("role").get<std::string>(),
		display_name && display_name->is_string() ? std::optional(display_name->get<std::string>()) : std::nullopt);
	record_audit(db, { pid, "member.add", "user", user_id, Json{ { "role", data.at("role") } } });
	return row_reply("member", select_member(db, mid), 201);
}

Reply update_member(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = db_param(ctx, "pid");
	require_role(db, pid, owner_only());
	const std::string mid = db_param(ctx, "mid");
	const Json data = parse_body(ctx, *update_member_schema(), "bad_body");
	const MemberBefore before = require_member(db, pid, mid);
	auto update = db.prepare("UPDATE \"project_members\" SET \"role\" = ? WHERE \"project_members\".\"id\" = ?");
	update.bind_all(data.at("role").get<std::string>(), mid);
	update.run();
	record_audit(db, { pid, "member.role_change", "user", before.user_id, Json{ { "from", before.role }, { "to", data.at("role") } } });
	return row_reply("member", select_member(db, mid));
}

Reply remove_member(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = db_param(ctx, "pid");
	require_role(db, pid, owner_only());
	const std::string mid = db_param(ctx, "mid");
	const MemberBefore before = require_member(db, pid, mid);
	auto stmt = db.prepare("DELETE FROM \"project_members\" WHERE \"project_members\".\"id\" = ?");
	stmt.bind_all(mid);
	stmt.run();
	record_audit(db, { pid, "member.remove", "user", before.user_id, Json{ { "role", before.role } } });
	return json_reply(Json{ { "ok", true } });
}

}

bool is_anatomia_repo(const std::string& text) {
	const auto alnum = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
	const auto segment = [&](std::string_view s) {
		if (s.empty() || !alnum(s[0])) return false;
		for (const char c : s) if (!alnum(c) && c != '.' && c != '_' && c != '-') return false;
		return true;
	};
	const std::string_view view = text;
	const auto slash = view.find('/');
	if (slash == std::string_view::npos) return segment(view);
	return segment(view.substr(0, slash)) && segment(view.substr(slash + 1));
}

std::vector<portus::RouteDef> project_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	r.emplace_back("POST", "/api/projects", [&app](RequestContext& ctx) { return create_project(app, ctx); });
	r.emplace_back("PATCH", "/api/projects/{pid}", [&app](RequestContext& ctx) { return update_project(app, ctx); });
	r.emplace_back("DELETE", "/api/projects/{pid}", [&app](RequestContext& ctx) { return delete_project(app, ctx); });
	r.emplace_back("POST", "/api/projects/{pid}/members", [&app](RequestContext& ctx) { return add_member(app, ctx); });
	r.emplace_back("PATCH", "/api/projects/{pid}/members/{mid}", [&app](RequestContext& ctx) { return update_member(app, ctx); });
	r.emplace_back("DELETE", "/api/projects/{pid}/members/{mid}", [&app](RequestContext& ctx) { return remove_member(app, ctx); });
	return r;
}

}
