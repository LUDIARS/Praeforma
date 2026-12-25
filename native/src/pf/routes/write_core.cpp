// Domain: spec-authoring
#include "pf/routes/write_core.hpp"

#include <algorithm>
#include <cctype>
#include <set>

#include "lapilli/text.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/domain_schemas.hpp"
#include "pf/routes/layout_schemas.hpp"
#include "pf/routes/object_schemas.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/routes/spec_schemas.hpp"
#include "pf/routes/transition_schemas.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

const std::vector<std::string>& edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner" };
	return roles;
}

//本文を読んで検査する。だめなら 400 bad_body (detail は error.flatten())
Json parse_body(const RequestContext& ctx, const zod::Schema& schema) {
	const auto body = request_json(ctx);
	const Json null_body(nullptr);
	const zod::Result r = zod::safe_parse(schema, body ? &*body : &null_body);
	if (!r.success()) throw AppError::bad_request("bad_body", r.flatten());
	return *r.data;
}

//lib/project-domain-validation.ts の requireProjectDomains
void require_project_domains(Connection& db, const std::string& pid, const std::vector<std::string>& ids) {
	std::vector<std::string> unique;
	for (const std::string& id : ids)
		if (std::find(unique.begin(), unique.end(), id) == unique.end()) unique.push_back(id);
	if (unique.empty()) throw AppError::bad_request("domain_required");
	std::string in;
	for (std::size_t i = 0; i < unique.size(); ++i) in += i == 0 ? "?" : ", ?";
	auto stmt = db.prepare("SELECT \"id\" FROM \"domains\" WHERE (\"domains\".\"project_id\" = ? AND \"domains\".\"id\" IN (" + in + "))");
	stmt.bind_text(1, pid);
	for (std::size_t i = 0; i < unique.size(); ++i) stmt.bind_text(static_cast<int>(i + 2), unique[i]);
	std::size_t rows = 0;
	stmt.for_each([&](const db::Row&) { ++rows; });
	if (rows != unique.size()) throw AppError::bad_request("domain_not_available");
}

//値を列に渡す (Drizzle と同じ: 文字列はそのまま、数は String(n)、jsonb は JSON.stringify、null は NULL)
void bind_value(db::Statement& stmt, int index, const Json& value, bool jsonb = false) {
	if (value.is_null()) stmt.bind_null(index);
	else if (jsonb) stmt.bind_text(index, lapilli::json::stringify(value));
	else if (value.is_string()) stmt.bind_text(index, value.get<std::string>());
	else if (value.is_number()) stmt.bind_number(index, lapilli::json::js_number_value(value));
	else if (value.is_boolean()) stmt.bind_text(index, value.get<bool>() ? "true" : "false");
	else stmt.bind_text(index, lapilli::json::stringify(value));
}

std::optional<Json> select_domain(Connection& db, const std::string& did, const std::optional<std::string>& pid) {
	auto stmt = db.prepare(db::select_from(db::domains()) + (pid ? " WHERE (\"id\" = ? AND \"project_id\" = ?) LIMIT ?" : " WHERE \"id\" = ? LIMIT ?"));
	if (pid) stmt.bind_all(did, *pid, 1);
	else stmt.bind_all(did, 1);
	return stmt.first([](const db::Row& row) { return db::read_row(row, db::domains()); });
}

Reply create_domain(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const Json data = parse_body(ctx, *domain_registration_schema());

	//親は他 project のものを指せない (入力検証なので name 重複より先に弾く)
	const Json* parent = field(data, "parent_id");
	if (parent && parent->is_string() && !parent->get<std::string>().empty()) require_project_domains(db, pid, { parent->get<std::string>() });

	const std::string name = data.at("name").get<std::string>();
	auto existing = db.prepare(db::select_from(db::domains()) + " WHERE (\"project_id\" = ? AND \"name\" = ?) LIMIT ?");
	existing.bind_all(pid, name, 1);
	if (existing.first([](const db::Row&) { return true; })) throw AppError::conflict("domain_name_exists");

	const std::string did = new_ulid();
	const Json* definition = field(data, "definition");
	const auto value_or_null = [&](const char* key) {
		const Json* v = field(data, key);
		return v ? *v : Json(nullptr);
	};
	auto insert = db.prepare("INSERT INTO \"domains\" (\"id\", \"project_id\", \"name\", \"definition_kind\", \"definition_value\", "
		"\"definition_revision\", \"description\", \"color\", \"icon\", \"parent_id\", \"max_count\", \"required_attrs\", \"anatomia_domain\") "
		"VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
	insert.bind_text(1, did);
	insert.bind_text(2, pid);
	insert.bind_text(3, name);
	bind_value(insert, 4, definition ? definition->at("kind") : Json(nullptr));
	insert.bind_text(5, definition ? definition->at("value").get<std::string>() : std::string());
	insert.bind_int64(6, definition ? 1 : 0);
	bind_value(insert, 7, value_or_null("description"));
	const Json* color = field(data, "color");
	insert.bind_text(8, color ? color->get<std::string>() : std::string("#888888"));
	bind_value(insert, 9, value_or_null("icon"));
	bind_value(insert, 10, value_or_null("parent_id"));
	bind_value(insert, 11, value_or_null("max_count"));
	const Json* attrs = field(data, "required_attrs");
	bind_value(insert, 12, attrs ? *attrs : Json::array(), true);
	bind_value(insert, 13, value_or_null("anatomia_domain"));
	insert.run();
	record_audit(db, { pid, "domain.create", "domain", did, Json{ { "name", name } } });
	const auto row = select_domain(db, did, std::nullopt);
	Json body = Json::object();
	body["domain"] = row ? *row : Json(nullptr);
	return json_reply(body, 201);
}

Reply update_domain(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string did = path_param(ctx, "did");
	const Json data = parse_body(ctx, *domain_update_schema());

	//親は他 project のものを指せない。自己参照も弾く (循環の最小ケース)
	const Json* parent = field(data, "parent_id");
	if (parent && parent->is_string() && !parent->get<std::string>().empty()) {
		if (parent->get<std::string>() == did) throw AppError::bad_request("domain_parent_self");
		require_project_domains(db, pid, { parent->get<std::string>() });
	}

	//対象が :pid のものかを絞ってから更新する
	auto before = db.prepare("SELECT \"id\" FROM \"domains\" WHERE (\"domains\".\"id\" = ? AND \"domains\".\"project_id\" = ?) LIMIT ?");
	before.bind_all(did, pid, 1);
	if (!before.first([](const db::Row&) { return true; })) throw AppError::not_found();

	static const std::vector<std::tuple<const char*, const char*, bool>> columns = {
		{ "name", "name", false }, { "description", "description", false }, { "color", "color", false }, { "icon", "icon", false },
		{ "parent_id", "parent_id", false }, { "max_count", "max_count", false }, { "required_attrs", "required_attrs", true },
		{ "anatomia_domain", "anatomia_domain", false },
	};
	std::string set = "\"updated_at\" = ?";
	std::vector<std::pair<const Json*, bool>> values;
	for (const auto& [key, column, jsonb] : columns) {
		const Json* v = field(data, key);
		if (!v) continue;
		set += std::string(", \"") + column + "\" = ?";
		values.emplace_back(v, jsonb);
	}
	auto update = db.prepare("UPDATE \"domains\" SET " + set + " WHERE (\"domains\".\"id\" = ? AND \"domains\".\"project_id\" = ?)");
	int i = 1;
	update.bind_text(i++, now_timestamp());
	for (const auto& [v, jsonb] : values) bind_value(update, i++, *v, jsonb);
	update.bind_text(i++, did);
	update.bind_text(i++, pid);
	update.run();
	record_audit(db, { pid, "domain.update", "domain", did, data });
	const auto row = select_domain(db, did, pid);
	if (!row) throw AppError::not_found();
	return json_reply(Json{ { "domain", *row } });
}

Reply delete_domain(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string did = path_param(ctx, "did");
	auto stmt = db.prepare("DELETE FROM \"domains\" WHERE (\"domains\".\"id\" = ? AND \"domains\".\"project_id\" = ?)");
	stmt.bind_all(did, pid);
	stmt.run();
	record_audit(db, { pid, "domain.delete", "domain", did, std::nullopt });
	return json_reply(Json{ { "ok", true } });
}

// ── objects (routes/objects.ts) ─────────────────────────────────────────

std::optional<Json> select_object(Connection& db, const std::string& oid) {
	auto stmt = db.prepare(db::select_from(db::objects()) + " WHERE \"objects\".\"id\" = ? LIMIT ?");
	stmt.bind_all(oid, 1);
	return stmt.first([](const db::Row& row) { return db::read_row(row, db::objects()); });
}

//URL の project に属し、削除されていない object か (無ければ 404)
void require_object_in_project(Connection& db, const std::string& pid, const std::string& oid) {
	auto stmt = db.prepare("SELECT \"id\" FROM \"objects\" WHERE (\"objects\".\"id\" = ? AND \"objects\".\"project_id\" = ? AND \"objects\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(oid, pid, 1);
	if (!stmt.first([](const db::Row&) { return true; })) throw AppError::not_found();
}

Reply create_object(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const Json data = parse_body(ctx, *object_create_schema());
	const std::string oid = new_ulid();
	const std::string domain_id = data.at("domain_id").get<std::string>();
	require_project_domains(db, pid, { domain_id });
	const auto value_or = [&](const char* key, Json fallback) {
		const Json* v = field(data, key);
		return v && !v->is_null() ? *v : fallback;
	};
	auto insert = db.prepare("INSERT INTO \"objects\" (\"id\", \"project_id\", \"domain_id\", \"label\", \"description\", \"placeholder_shape\", "
		"\"placeholder_color\", \"placeholder_image_asset_id\", \"parent_object_id\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
	insert.bind_text(1, oid);
	insert.bind_text(2, pid);
	insert.bind_text(3, domain_id);
	insert.bind_text(4, data.at("label").get<std::string>());
	bind_value(insert, 5, value_or("description", nullptr));
	bind_value(insert, 6, value_or("placeholder_shape", "cube"));
	bind_value(insert, 7, value_or("placeholder_color", "#888888"));
	bind_value(insert, 8, value_or("placeholder_image_asset_id", nullptr));
	bind_value(insert, 9, value_or("parent_object_id", nullptr));
	insert.run();
	record_audit(db, { pid, "object.create", "object", oid, Json{ { "label", data.at("label") }, { "domain_id", domain_id } } });
	const auto row = select_object(db, oid);
	Json body = Json::object();
	body["object"] = row ? *row : Json(nullptr);
	return json_reply(body, 201);
}

Reply update_object(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string oid = path_param(ctx, "oid");
	const Json data = parse_body(ctx, *object_update_schema());
	require_object_in_project(db, pid, oid);
	const Json* domain = field(data, "domain_id");
	if (domain) require_project_domains(db, pid, { domain->get<std::string>() });

	//Node 版の patch の組み立て順 (updated_at, description, domain_id, label, ...)
	static const std::vector<std::pair<const char*, const char*>> columns = {
		{ "description", "description" }, { "domain_id", "domain_id" }, { "label", "label" },
		{ "placeholder_shape", "placeholder_shape" }, { "placeholder_color", "placeholder_color" },
		{ "placeholder_image_asset_id", "placeholder_image_asset_id" }, { "parent_object_id", "parent_object_id" },
	};
	std::string set = "\"updated_at\" = ?";
	std::vector<const Json*> values;
	for (const auto& [key, column] : columns) {
		const Json* v = field(data, key);
		if (!v) continue;
		set += std::string(", \"") + column + "\" = ?";
		values.push_back(v);
	}
	auto update = db.prepare("UPDATE \"objects\" SET " + set
		+ " WHERE (\"objects\".\"id\" = ? AND \"objects\".\"project_id\" = ? AND \"objects\".\"deleted_at\" IS NULL)");
	int i = 1;
	update.bind_text(i++, now_timestamp());
	for (const Json* v : values) bind_value(update, i++, *v);
	update.bind_text(i++, oid);
	update.bind_text(i++, pid);
	update.run();
	record_audit(db, { pid, "object.update", "object", oid, data });
	const auto row = select_object(db, oid);
	if (!row) throw AppError::not_found();
	return json_reply(Json{ { "object", *row } });
}

Reply delete_object(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string oid = path_param(ctx, "oid");
	require_object_in_project(db, pid, oid);
	const std::string now = now_timestamp();
	auto stmt = db.prepare("UPDATE \"objects\" SET \"updated_at\" = ?, \"deleted_at\" = ? WHERE (\"objects\".\"id\" = ? AND \"objects\".\"project_id\" = ?)");
	stmt.bind_all(now, now, oid, pid);
	stmt.run();
	record_audit(db, { pid, "object.delete", "object", oid, std::nullopt });
	return json_reply(Json{ { "ok", true } });
}

//全件消してから一度の INSERT で入れ直す。失敗すれば前の属性が残る
Reply replace_object_attrs(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string oid = path_param(ctx, "oid");
	require_object_in_project(db, pid, oid);
	const Json data = parse_body(ctx, *object_attrs_bulk_schema());
	const Json& attrs = data.at("attrs");
	std::vector<std::string> keys;
	for (const Json& a : attrs) {
		const Json* value = field(a, "value");
		if (!value || value->is_null()) throw AppError::bad_request("attr_value_required");
		keys.push_back(a.at("key").get<std::string>());
	}
	if (has_duplicate(keys)) throw AppError::bad_request("attr_key_duplicated");
	in_transaction(db, [&] {
		lock_row(db, "objects", oid);
		auto del = db.prepare("DELETE FROM \"object_attrs\" WHERE \"object_attrs\".\"object_id\" = ?");
		del.bind_text(1, oid);
		del.run();
		if (attrs.empty()) return;
		std::string sql = "INSERT INTO \"object_attrs\" (\"object_id\", \"key\", \"value\") VALUES ";
		for (std::size_t n = 0; n < attrs.size(); ++n) sql += n == 0 ? "(?, ?, ?)" : ", (?, ?, ?)";
		auto insert = db.prepare(sql);
		int i = 1;
		for (const Json& a : attrs) {
			insert.bind_text(i++, oid);
			insert.bind_text(i++, a.at("key").get<std::string>());
			insert.bind_text(i++, lapilli::json::stringify(a.at("value")));
		}
		insert.run();
	});
	record_audit(db, { pid, "object.attrs_replace", "object", oid, Json{ { "count", attrs.size() } } });
	auto rows = db.prepare(db::select_from(db::object_attrs()) + " WHERE \"object_attrs\".\"object_id\" = ?");
	rows.bind_text(1, oid);
	Json items = Json::array();
	rows.for_each([&](const db::Row& row) { items.push_back(db::read_row(row, db::object_attrs())); });
	return json_reply(Json{ { "attrs", items } });
}

// ── layouts (routes/layouts.ts) ─────────────────────────────────────────

const std::vector<std::string>& transform_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer" };
	return roles;
}

std::optional<Json> select_by_id(Connection& db, const db::Table& table, const std::string& id) {
	auto stmt = db.prepare(db::select_from(table) + " WHERE \"" + table.name + "\".\"id\" = ? LIMIT ?");
	stmt.bind_all(id, 1);
	return stmt.first([&](const db::Row& row) { return db::read_row(row, table); });
}

//pid の project に属する layout か (削除済みも含む。別 project のものは 404)
void require_layout_in_project(Connection& db, const std::string& pid, const std::string& lid) {
	auto stmt = db.prepare("SELECT \"id\" FROM \"layouts\" WHERE (\"layouts\".\"id\" = ? AND \"layouts\".\"project_id\" = ?) LIMIT ?");
	stmt.bind_all(lid, pid, 1);
	if (!stmt.first([](const db::Row&) { return true; })) throw AppError::not_found();
}

//Drizzle の update(...).set(patch): key があるものだけを列に入れる。jsonb は JSON.stringify
struct SetColumn {
	const char* key;
	const char* column;
	bool jsonb;
};

void run_update(Connection& db, const std::string& table, const Json& data, const std::vector<SetColumn>& columns,
	std::optional<std::string> updated_at, const std::string& where, const std::vector<std::string>& where_values) {
	std::string set;
	std::vector<std::pair<const Json*, bool>> values;
	if (updated_at) set = "\"updated_at\" = ?";
	for (const SetColumn& c : columns) {
		const Json* v = field(data, c.key);
		if (!v) continue;
		set += std::string(set.empty() ? "" : ", ") + "\"" + c.column + "\" = ?";
		values.emplace_back(v, c.jsonb);
	}
	//set が空なら Drizzle は投げる (Node 版は 500)
	if (set.empty()) throw std::runtime_error("No values to set");
	auto update = db.prepare("UPDATE \"" + table + "\" SET " + set + " WHERE " + where);
	int i = 1;
	if (updated_at) update.bind_text(i++, *updated_at);
	for (const auto& [v, jsonb] : values) bind_value(update, i++, *v, jsonb);
	for (const std::string& w : where_values) update.bind_text(i++, w);
	update.run();
}

Reply create_layout(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const Json data = parse_body(ctx, *layout_create_schema());
	const Json* scene = field(data, "anatomia_scene_id");
	const std::optional<std::string> scene_id = scene ? std::optional(scene->get<std::string>()) : std::nullopt;
	if (scene_id) {
		//同じ解析シーンは 1 度だけ登録する
		auto existing = db.prepare("SELECT \"id\" FROM \"layouts\" WHERE (\"layouts\".\"project_id\" = ? AND \"layouts\".\"anatomia_scene_id\" = ? AND \"layouts\".\"deleted_at\" IS NULL) LIMIT ?");
		existing.bind_all(pid, *scene_id, 1);
		const auto id = existing.first([](const db::Row& row) { return std::string(row.text(0)); });
		if (id) throw AppError::conflict("anatomia_scene_already_registered", Json{ { "layout_id", *id } });
	}
	const std::string lid = new_ulid();
	const std::string name = data.at("name").get<std::string>();
	const auto value_or = [&](const char* key, Json fallback) {
		const Json* v = field(data, key);
		return v && !v->is_null() ? *v : fallback;
	};
	auto insert = db.prepare("INSERT INTO \"layouts\" (\"id\", \"project_id\", \"name\", \"description\", \"kind\", \"is_default\", \"anatomia_scene_id\") "
		"VALUES (?, ?, ?, ?, ?, ?, ?)");
	insert.bind_text(1, lid);
	insert.bind_text(2, pid);
	insert.bind_text(3, name);
	bind_value(insert, 4, value_or("description", nullptr));
	bind_value(insert, 5, value_or("kind", "world-3d"));
	bind_value(insert, 6, value_or("is_default", false));
	bind_value(insert, 7, scene_id ? Json(*scene_id) : Json(nullptr));
	try {
		insert.run();
	} catch (const std::runtime_error& e) {
		//同時登録は uq_layouts_project_anatomia_scene が止める
		if (scene_id && std::string(e.what()).find("uq_layouts_project_anatomia_scene") != std::string::npos)
			throw AppError::conflict("anatomia_scene_already_registered");
		throw;
	}
	Json meta = Json{ { "name", name } };
	if (scene_id) meta["anatomia_scene_id"] = *scene_id;
	record_audit(db, { pid, "layout.create", "layout", lid, meta });
	const auto row = select_by_id(db, db::layouts(), lid);
	Json body = Json::object();
	body["layout"] = row ? *row : Json(nullptr);
	return json_reply(body, 201);
}

Reply update_layout(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string lid = path_param(ctx, "lid");
	require_layout_in_project(db, pid, lid);
	const Json data = parse_body(ctx, *layout_update_schema());
	run_update(db, "layouts", data,
		{ { "name", "name", false }, { "description", "description", false }, { "kind", "kind", false }, { "is_default", "is_default", false } },
		now_timestamp(), "(\"layouts\".\"id\" = ? AND \"layouts\".\"project_id\" = ?)", { lid, pid });
	record_audit(db, { pid, "layout.update", "layout", lid, data });
	const auto row = select_by_id(db, db::layouts(), lid);
	if (!row) throw AppError::not_found();
	return json_reply(Json{ { "layout", *row } });
}

Reply delete_layout(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string lid = path_param(ctx, "lid");
	require_layout_in_project(db, pid, lid);
	const std::string now = now_timestamp();
	auto stmt = db.prepare("UPDATE \"layouts\" SET \"updated_at\" = ?, \"deleted_at\" = ? WHERE (\"layouts\".\"id\" = ? AND \"layouts\".\"project_id\" = ?)");
	stmt.bind_all(now, now, lid, pid);
	stmt.run();
	record_audit(db, { pid, "layout.delete", "layout", lid, std::nullopt });
	return json_reply(Json{ { "ok", true } });
}

Json select_placements(Connection& db, const std::string& lid) {
	auto rows = db.prepare(db::select_from(db::layout_objects()) + " WHERE \"layout_objects\".\"layout_id\" = ? ORDER BY \"layout_objects\".\"ordinal\" ASC");
	rows.bind_text(1, lid);
	Json items = Json::array();
	rows.for_each([&](const db::Row& row) { items.push_back(db::read_row(row, db::layout_objects())); });
	return items;
}

//一括 replace。id が今の配置にあれば UPDATE、無ければ INSERT (planner/owner のみ)、本文に無い配置は DELETE (planner/owner のみ)。
//全部を 1 つにまとめて書く (途中で失敗すれば、どれも書かなかったことになる)
Reply replace_placements(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = require_role(db, pid, transform_roles());
	const std::string lid = path_param(ctx, "lid");
	require_layout_in_project(db, pid, lid);
	const Json data = parse_body(ctx, *layout_objects_bulk_schema());
	const bool is_planner = role == "owner" || role == "planner";

	const Json& items = data.at("items");
	in_transaction(db, [&] {
		lock_row(db, "layouts", lid);
		struct Existing {
			std::string id;
			bool lock_transform;
			std::string object_id;
		};
		std::vector<Existing> existing;
		{
			auto stmt = db.prepare("SELECT \"id\", \"lock_transform\", \"object_id\" FROM \"layout_objects\" WHERE \"layout_objects\".\"layout_id\" = ?");
			stmt.bind_text(1, lid);
			stmt.for_each([&](const db::Row& row) { existing.push_back({ std::string(row.text(0)), row.text(1) == "t", std::string(row.text(2)) }); });
		}
		const auto find = [&](const std::string& id) -> const Existing* {
			for (const Existing& e : existing)
				if (e.id == id) return &e;
			return nullptr;
		};
		const auto placed = [&](const Json& item) {
			const Json* id = field(item, "id");
			return id && !id->get<std::string>().empty() ? find(id->get<std::string>()) : nullptr;
		};
		//新しく置く物は同じ project の、親は同じ画面の物に限る。書く前に全件を見る
		for (const Json& item : items) {
			if (const Json* parent = field(item, "parent_layout_object_id"); parent && !parent->is_null() && !find(parent->get<std::string>()))
				throw AppError::bad_request("parent_not_in_layout");
			if (is_planner && !placed(item)) {
				auto stmt = db.prepare("SELECT 1 FROM \"objects\" WHERE (\"id\" = ? AND \"project_id\" = ? AND \"deleted_at\" IS NULL) LIMIT ?");
				stmt.bind_all(item.at("object_id").get<std::string>(), pid, 1);
				if (!stmt.first([](const db::Row&) { return true; })) throw AppError::bad_request("object_not_in_project");
			}
		}
		//残す配置と新しく置く物を合わせて、同じ物は画面に 1 つまで
		std::set<std::string> kept;
		std::vector<std::string> objects;
		for (const Json& item : items) {
			if (const Existing* e = placed(item)) kept.insert(e->id);
			else objects.push_back(item.at("object_id").get<std::string>());
		}
		for (const Existing& e : existing)
			if (kept.contains(e.id)) objects.push_back(e.object_id);
		if (is_planner && has_duplicate(objects)) throw AppError::bad_request("object_placed_twice");
		//削除 — planner/owner のみ。同じ物を置き直せるように、足す前に消す
		if (is_planner) {
			for (const Existing& e : existing) {
				if (kept.contains(e.id)) continue;
				auto del = db.prepare("DELETE FROM \"layout_objects\" WHERE \"layout_objects\".\"id\" = ?");
				del.bind_text(1, e.id);
				del.run();
			}
		}
		for (const Json& item : items) {
			const Existing* before = placed(item);
			if (before) {
				if (before->lock_transform && !is_planner) throw AppError::forbidden("placement_locked_for_designer");
				Json patch = Json::object();
				for (const char* key : { "position", "rotation", "scale", "parent_layout_object_id", "ordinal" })
					if (const Json* v = field(item, key)) patch[key] = *v;
				if (const Json* v = field(item, "lock_transform"); v && is_planner) patch["lock_transform"] = *v;
				run_update(db, "layout_objects", patch,
					{ { "position", "position", true }, { "rotation", "rotation", true }, { "scale", "scale", true },
						{ "parent_layout_object_id", "parent_layout_object_id", false }, { "lock_transform", "lock_transform", false },
						{ "ordinal", "ordinal", false } },
					now_timestamp(), "\"layout_objects\".\"id\" = ?", { before->id });
			} else {
				//新規 INSERT は planner/owner のみ
				if (!is_planner) throw AppError::forbidden("insert_requires_planner");
				const auto value_or = [&](const char* key, Json fallback) {
					const Json* v = field(item, key);
					return v && !v->is_null() ? *v : fallback;
				};
				auto insert = db.prepare("INSERT INTO \"layout_objects\" (\"id\", \"layout_id\", \"object_id\", \"position\", \"rotation\", \"scale\", "
					"\"parent_layout_object_id\", \"lock_transform\", \"ordinal\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
				insert.bind_text(1, new_ulid());
				insert.bind_text(2, lid);
				insert.bind_text(3, item.at("object_id").get<std::string>());
				bind_value(insert, 4, value_or("position", Json::array({ 0, 0, 0 })), true);
				bind_value(insert, 5, value_or("rotation", Json::array({ 0, 0, 0 })), true);
				bind_value(insert, 6, value_or("scale", Json::array({ 1, 1, 1 })), true);
				bind_value(insert, 7, value_or("parent_layout_object_id", nullptr));
				bind_value(insert, 8, value_or("lock_transform", false));
				bind_value(insert, 9, value_or("ordinal", 0));
				insert.run();
			}
		}
	});
	record_audit(db, { pid, "layout.placements_replace", "layout", lid, Json{ { "count", items.size() } } });
	return json_reply(Json{ { "layout_objects", select_placements(db, lid) } });
}

Reply create_camera(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string lid = path_param(ctx, "lid");
	require_layout_in_project(db, pid, lid);
	const Json data = parse_body(ctx, *camera_schema());
	const std::string cid = new_ulid();
	const auto value_or = [&](const char* key, Json fallback) {
		const Json* v = field(data, key);
		return v && !v->is_null() ? *v : fallback;
	};
	auto insert = db.prepare("INSERT INTO \"cameras\" (\"id\", \"layout_id\", \"name\", \"kind\", \"position\", \"target\", \"up\", \"fov\", "
		"\"ortho_size\", \"near\", \"far\", \"is_default\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
	insert.bind_text(1, cid);
	insert.bind_text(2, lid);
	insert.bind_text(3, data.at("name").get<std::string>());
	bind_value(insert, 4, value_or("kind", "perspective"));
	bind_value(insert, 5, value_or("position", Json::array({ 0, 5, -10 })), true);
	bind_value(insert, 6, value_or("target", Json::array({ 0, 0, 0 })), true);
	bind_value(insert, 7, value_or("up", Json::array({ 0, 1, 0 })), true);
	bind_value(insert, 8, value_or("fov", 60.0));
	bind_value(insert, 9, value_or("ortho_size", 10.0));
	bind_value(insert, 10, value_or("near", 0.1));
	bind_value(insert, 11, value_or("far", 1000.0));
	bind_value(insert, 12, value_or("is_default", false));
	insert.run();
	record_audit(db, { pid, "camera.create", "camera", cid, Json{ { "layout_id", lid }, { "name", data.at("name") } } });
	const auto row = select_by_id(db, db::cameras(), cid);
	Json body = Json::object();
	body["camera"] = row ? *row : Json(nullptr);
	return json_reply(body, 201);
}

std::optional<Json> select_camera_in_layout(Connection& db, const std::string& cid, const std::string& lid) {
	auto stmt = db.prepare(db::select_from(db::cameras()) + " WHERE (\"cameras\".\"id\" = ? AND \"cameras\".\"layout_id\" = ?) LIMIT ?");
	stmt.bind_all(cid, lid, 1);
	return stmt.first([](const db::Row& row) { return db::read_row(row, db::cameras()); });
}

Reply update_camera(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string lid = path_param(ctx, "lid");
	const std::string cid = path_param(ctx, "cid");
	require_layout_in_project(db, pid, lid);
	const Json data = parse_body(ctx, *camera_update_schema());
	if (!select_camera_in_layout(db, cid, lid)) throw AppError::not_found();
	run_update(db, "cameras", data,
		{ { "name", "name", false }, { "kind", "kind", false }, { "position", "position", true }, { "target", "target", true },
			{ "up", "up", true }, { "fov", "fov", false }, { "ortho_size", "ortho_size", false }, { "near", "near", false },
			{ "far", "far", false }, { "is_default", "is_default", false } },
		std::nullopt, "(\"cameras\".\"id\" = ? AND \"cameras\".\"layout_id\" = ?)", { cid, lid });
	record_audit(db, { pid, "camera.update", "camera", cid, data });
	const auto row = select_camera_in_layout(db, cid, lid);
	if (!row) throw AppError::not_found();
	return json_reply(Json{ { "camera", *row } });
}

Reply delete_camera(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string lid = path_param(ctx, "lid");
	const std::string cid = path_param(ctx, "cid");
	require_layout_in_project(db, pid, lid);
	auto stmt = db.prepare("DELETE FROM \"cameras\" WHERE (\"cameras\".\"id\" = ? AND \"cameras\".\"layout_id\" = ?)");
	stmt.bind_all(cid, lid);
	stmt.run();
	record_audit(db, { pid, "camera.delete", "camera", cid, std::nullopt });
	return json_reply(Json{ { "ok", true } });
}

// ── specs (routes/specs.ts) ─────────────────────────────────────────────

void require_spec_in_project(Connection& db, const std::string& pid, const std::string& sid) {
	auto stmt = db.prepare("SELECT \"id\" FROM \"specs\" WHERE (\"specs\".\"id\" = ? AND \"specs\".\"project_id\" = ? AND \"specs\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(sid, pid, 1);
	if (!stmt.first([](const db::Row&) { return true; })) throw AppError::not_found();
}

std::vector<std::string> domain_refs(const Json& targets) {
	std::vector<std::string> refs;
	for (const Json& t : targets)
		if (t.at("kind").get<std::string>() == "domain") refs.push_back(t.at("ref_id").get<std::string>());
	return refs;
}

//spec_targets へ一度の INSERT で入れる
void insert_spec_targets(Connection& db, const std::string& sid, const Json& targets) {
	std::string sql = "INSERT INTO \"spec_targets\" (\"id\", \"spec_id\", \"kind\", \"ref_id\") VALUES ";
	for (std::size_t n = 0; n < targets.size(); ++n) sql += n == 0 ? "(default, ?, ?, ?)" : ", (default, ?, ?, ?)";
	auto insert = db.prepare(sql);
	int i = 1;
	for (const Json& t : targets) {
		insert.bind_text(i++, sid);
		insert.bind_text(i++, t.at("kind").get<std::string>());
		insert.bind_text(i++, t.at("ref_id").get<std::string>());
	}
	insert.run();
}

//spec_acceptance へ一度の INSERT で入れる (ordinal が無ければ位置)。
//id は、作成 (POST) では常に ULID、置き換え (PUT) では本文の id があればそれ (Node 版と同じ)
void insert_spec_acceptance(Connection& db, const std::string& sid, const Json& items, bool use_given_id) {
	std::string sql = "INSERT INTO \"spec_acceptance\" (\"id\", \"spec_id\", \"ordinal\", \"text\", \"level\", \"expression\", \"kind\", \"enabled\", "
		"\"created_at\", \"updated_at\") VALUES ";
	for (std::size_t n = 0; n < items.size(); ++n) sql += n == 0 ? "(?, ?, ?, ?, ?, ?, ?, ?, default, default)" : ", (?, ?, ?, ?, ?, ?, ?, ?, default, default)";
	auto insert = db.prepare(sql);
	int i = 1;
	for (std::size_t n = 0; n < items.size(); ++n) {
		const Json& a = items[n];
		const auto value_or = [&](const char* key, Json fallback) {
			const Json* v = field(a, key);
			return v && !v->is_null() ? *v : fallback;
		};
		const Json* id = field(a, "id");
		insert.bind_text(i++, use_given_id && id ? id->get<std::string>() : new_ulid());
		insert.bind_text(i++, sid);
		bind_value(insert, i++, value_or("ordinal", static_cast<double>(n)));
		insert.bind_text(i++, a.at("text").get<std::string>());
		bind_value(insert, i++, value_or("level", "manual"));
		bind_value(insert, i++, value_or("expression", nullptr));
		bind_value(insert, i++, value_or("kind", "positive"));
		bind_value(insert, i++, value_or("enabled", true));
	}
	insert.run();
}

//同じ対象を二度結べない
void require_distinct_targets(const Json& targets) {
	std::vector<std::string> keys;
	for (const Json& t : targets) keys.push_back(t.at("kind").get<std::string>() + " " + t.at("ref_id").get<std::string>());
	if (has_duplicate(keys)) throw AppError::bad_request("target_duplicated");
}

//level が manual 以外なら expression が要る
void require_expressions(const Json& items) {
	for (const Json& item : items) {
		const Json* level = field(item, "level");
		const Json* expression = field(item, "expression");
		const bool has_expression = expression && expression->is_string() && !expression->get<std::string>().empty();
		if (level && level->get<std::string>() != "manual" && !has_expression) throw AppError::bad_request("expression_required_for_non_manual");
	}
}

Reply create_spec(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const Json data = parse_body(ctx, *spec_create_schema());
	const Json* targets = field(data, "targets");
	const Json* acceptance = field(data, "acceptance");
	if (targets) require_distinct_targets(*targets);
	if (acceptance) require_expressions(*acceptance);
	//domain の target が 1 つも無ければ domain_required (Node 版と同じ)
	require_project_domains(db, pid, targets ? domain_refs(*targets) : std::vector<std::string>{});

	const std::string code = data.at("code").get<std::string>();
	auto existing = db.prepare("SELECT \"id\" FROM \"specs\" WHERE (\"specs\".\"project_id\" = ? AND \"specs\".\"code\" = ?) LIMIT ?");
	existing.bind_all(pid, code, 1);
	if (existing.first([](const db::Row&) { return true; })) throw AppError::conflict("spec_code_exists");

	const std::string sid = new_ulid();
	const auto value_or = [&](const char* key, Json fallback) {
		const Json* v = field(data, key);
		return v && !v->is_null() ? *v : fallback;
	};
	auto insert = db.prepare("INSERT INTO \"specs\" (\"id\", \"project_id\", \"code\", \"title\", \"description\", \"priority\", \"category\", "
		"\"preconditions\", \"postconditions\", \"measurements\", \"contracts\", \"status\", \"created_by\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
	insert.bind_text(1, sid);
	insert.bind_text(2, pid);
	insert.bind_text(3, code);
	insert.bind_text(4, data.at("title").get<std::string>());
	bind_value(insert, 5, value_or("description", nullptr));
	bind_value(insert, 6, value_or("priority", "should"));
	bind_value(insert, 7, value_or("category", "behavior"));
	bind_value(insert, 8, value_or("preconditions", Json::array()), true);
	bind_value(insert, 9, value_or("postconditions", Json::array()), true);
	bind_value(insert, 10, value_or("measurements", Json::array()), true);
	bind_value(insert, 11, value_or("contracts", Json::array()), true);
	bind_value(insert, 12, value_or("status", "draft"));
	insert.bind_text(13, current_identity().user_id);
	in_transaction(db, [&] {
		insert.run();
		if (targets && !targets->empty()) insert_spec_targets(db, sid, *targets);
		if (acceptance && !acceptance->empty()) insert_spec_acceptance(db, sid, *acceptance, false);
	});
	record_audit(db, { pid, "spec.create", "spec", sid, Json{ { "code", code }, { "title", data.at("title") } } });
	const auto row = select_by_id(db, db::specs(), sid);
	Json body = Json::object();
	body["spec"] = row ? *row : Json(nullptr);
	return json_reply(body, 201);
}

std::optional<Json> select_spec_in_project(Connection& db, const std::string& pid, const std::string& sid) {
	auto stmt = db.prepare(db::select_from(db::specs())
		+ " WHERE (\"specs\".\"id\" = ? AND \"specs\".\"project_id\" = ? AND \"specs\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(sid, pid, 1);
	return stmt.first([](const db::Row& row) { return db::read_row(row, db::specs()); });
}

//楽観ロック: prev_version が今の version でなければ 409 version_conflict
Reply update_spec(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string sid = path_param(ctx, "sid");
	const Json data = parse_body(ctx, *spec_update_schema());
	const auto before = select_spec_in_project(db, pid, sid);
	if (!before) throw AppError::not_found();
	const Json& version = before->at("version");
	const Json& prev = data.at("prev_version");
	const auto conflict = [&](const Json& now) {
		return AppError::conflict("version_conflict", Json{ { "server_version", now }, { "provided_version", prev } });
	};
	if (lapilli::json::js_number_value(version) != lapilli::json::js_number_value(prev)) throw conflict(version);
	const double next = lapilli::json::js_number_value(version) + 1;

	std::string set = "\"version\" = ?, \"updated_at\" = ?";
	static const std::vector<SetColumn> columns = {
		{ "title", "title", false }, { "description", "description", false }, { "priority", "priority", false },
		{ "category", "category", false }, { "preconditions", "preconditions", true }, { "postconditions", "postconditions", true },
		{ "measurements", "measurements", true }, { "contracts", "contracts", true }, { "status", "status", false },
	};
	std::vector<std::pair<const Json*, bool>> values;
	for (const SetColumn& c : columns) {
		const Json* v = field(data, c.key);
		if (!v) continue;
		set += std::string(", \"") + c.column + "\" = ?";
		values.emplace_back(v, c.jsonb);
	}
	const std::string scope = "(\"specs\".\"id\" = ? AND \"specs\".\"project_id\" = ? AND \"specs\".\"deleted_at\" IS NULL)";
	//版を条件に入れて書く。読んだ後に別の更新が入っていたら 1 行も当たらない
	auto update = db.prepare("UPDATE \"specs\" SET " + set + " WHERE " + scope + " AND \"specs\".\"version\" = ? RETURNING \"id\"");
	int i = 1;
	update.bind_number(i++, next);
	update.bind_text(i++, now_timestamp());
	for (const auto& [v, jsonb] : values) bind_value(update, i++, *v, jsonb);
	update.bind_text(i++, sid);
	update.bind_text(i++, pid);
	update.bind_number(i++, lapilli::json::js_number_value(version));
	if (!update.first([](const db::Row&) { return true; })) {
		const auto now = select_spec_in_project(db, pid, sid);
		if (!now) throw AppError::not_found();
		throw conflict(now->at("version"));
	}
	record_audit(db, { pid, "spec.update", "spec", sid, Json{ { "from_version", version }, { "to_version", next } } });
	const auto row = select_spec_in_project(db, pid, sid);
	//行が無ければ Node 版は { spec: undefined } → {}
	return json_reply(row ? Json{ { "spec", *row } } : Json::object());
}

Reply delete_spec(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string sid = path_param(ctx, "sid");
	const std::string now = now_timestamp();
	auto stmt = db.prepare("UPDATE \"specs\" SET \"updated_at\" = ?, \"deleted_at\" = ? WHERE (\"specs\".\"id\" = ? AND \"specs\".\"project_id\" = ?)");
	stmt.bind_all(now, now, sid, pid);
	stmt.run();
	record_audit(db, { pid, "spec.delete", "spec", sid, std::nullopt });
	return json_reply(Json{ { "ok", true } });
}

Reply replace_spec_targets(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string sid = path_param(ctx, "sid");
	const Json data = parse_body(ctx, *spec_targets_replace_schema());
	const Json& targets = data.at("targets");
	require_distinct_targets(targets);
	require_spec_in_project(db, pid, sid);
	if (const auto refs = domain_refs(targets); !refs.empty()) require_project_domains(db, pid, refs);
	in_transaction(db, [&] {
		lock_row(db, "specs", sid);
		auto del = db.prepare("DELETE FROM \"spec_targets\" WHERE \"spec_targets\".\"spec_id\" = ?");
		del.bind_text(1, sid);
		del.run();
		if (!targets.empty()) insert_spec_targets(db, sid, targets);
	});
	record_audit(db, { pid, "spec.targets_replace", "spec", sid, Json{ { "count", targets.size() } } });
	auto rows = db.prepare(db::select_from(db::spec_targets()) + " WHERE \"spec_targets\".\"spec_id\" = ?");
	rows.bind_text(1, sid);
	Json items = Json::array();
	rows.for_each([&](const db::Row& row) { items.push_back(db::read_row(row, db::spec_targets())); });
	return json_reply(Json{ { "targets", items } });
}

Reply replace_spec_acceptance(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string sid = path_param(ctx, "sid");
	const Json data = parse_body(ctx, *spec_acceptance_replace_schema());
	const Json& items = data.at("items");
	require_expressions(items);
	std::vector<std::string> ids;
	for (const Json& item : items)
		if (const Json* id = field(item, "id")) ids.push_back(id->get<std::string>());
	if (has_duplicate(ids)) throw AppError::bad_request("acceptance_id_duplicated");
	require_spec_in_project(db, pid, sid);
	for (const std::string& id : ids) {
		auto taken = db.prepare("SELECT 1 FROM \"spec_acceptance\" WHERE (\"id\" = ? AND \"spec_id\" <> ?)");
		taken.bind_all(id, sid);
		if (taken.first([](const db::Row&) { return true; })) throw AppError::conflict("acceptance_id_taken");
	}
	in_transaction(db, [&] {
		lock_row(db, "specs", sid);
		auto del = db.prepare("DELETE FROM \"spec_acceptance\" WHERE \"spec_acceptance\".\"spec_id\" = ?");
		del.bind_text(1, sid);
		del.run();
		if (!items.empty()) insert_spec_acceptance(db, sid, items, true);
	});
	record_audit(db, { pid, "spec.acceptance_replace", "spec", sid, Json{ { "count", items.size() } } });
	auto rows = db.prepare(db::select_from(db::spec_acceptance()) + " WHERE \"spec_acceptance\".\"spec_id\" = ? ORDER BY \"spec_acceptance\".\"ordinal\" ASC");
	rows.bind_text(1, sid);
	Json out = Json::array();
	rows.for_each([&](const db::Row& row) { out.push_back(db::read_row(row, db::spec_acceptance())); });
	return json_reply(Json{ { "acceptance", out } });
}

// ── transitions (routes/transitions.ts) ────────────────────────────────

//validateTransitionRefs: 両端の layout が project にあり (削除済みは除く)、起点の配置が from_layout にあること
void validate_transition_refs(Connection& db, const std::string& pid, const std::string& from, const std::optional<std::string>& source,
	const std::string& to) {
	std::vector<std::string> ids;
	auto layouts = db.prepare("SELECT \"id\" FROM \"layouts\" WHERE (\"layouts\".\"project_id\" = ? AND \"layouts\".\"deleted_at\" IS NULL)");
	layouts.bind_text(1, pid);
	layouts.for_each([&](const db::Row& row) { ids.emplace_back(row.text(0)); });
	const auto has = [&](const std::string& id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
	if (!has(from)) throw AppError::bad_request("from_layout_not_in_project");
	if (!has(to)) throw AppError::bad_request("to_layout_not_in_project");
	if (source && !source->empty()) {
		auto placement = db.prepare("SELECT \"layout_id\" FROM \"layout_objects\" WHERE \"layout_objects\".\"id\" = ? LIMIT ?");
		placement.bind_all(*source, 1);
		const auto layout_id = placement.first([](const db::Row& row) { return std::string(row.text(0)); });
		if (!layout_id) throw AppError::bad_request("source_object_not_found");
		if (*layout_id != from) throw AppError::bad_request("source_object_not_on_from_layout");
	}
}

//一意の索引 (同じ起点と条件など) に当たったら 409 transition_exists
//RETURNING で行が返ったか (版の条件に当たらなければ false)
bool run_transition_write(db::Statement& stmt) {
	try {
		return stmt.first([](const db::Row&) { return true; }).has_value();
	} catch (const std::runtime_error& e) {
		std::string message = e.what();
		std::transform(message.begin(), message.end(), message.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (message.find("unique") != std::string::npos || message.find("duplicate") != std::string::npos)
			throw AppError::conflict("transition_exists");
		throw;
	}
}

std::optional<std::string> optional_string(const Json* value) {
	if (!value || value->is_null()) return std::nullopt;
	return value->get<std::string>();
}

Reply create_transition(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const Json data = parse_body(ctx, *transition_create_schema());
	const std::string from = data.at("from_layout_id").get<std::string>();
	const std::string to = data.at("to_layout_id").get<std::string>();
	const auto source = optional_string(field(data, "source_object_id"));
	validate_transition_refs(db, pid, from, source, to);
	const std::string tid = new_ulid();
	auto insert = db.prepare("INSERT INTO \"transitions\" (\"id\", \"project_id\", \"from_layout_id\", \"source_object_id\", \"to_layout_id\", "
		"\"trigger\", \"condition\", \"label\", \"ordinal\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) RETURNING \"id\"");
	insert.bind_text(1, tid);
	insert.bind_text(2, pid);
	insert.bind_text(3, from);
	bind_value(insert, 4, source ? Json(*source) : Json(nullptr));
	insert.bind_text(5, to);
	bind_value(insert, 6, data.at("trigger"));
	bind_value(insert, 7, data.at("condition"));
	const Json* label = field(data, "label");
	bind_value(insert, 8, label ? *label : Json(nullptr));
	bind_value(insert, 9, data.at("ordinal"));
	run_transition_write(insert);
	record_audit(db, { pid, "transition.create", "transition", tid, data });
	const auto row = select_by_id(db, db::transitions(), tid);
	Json body = Json::object();
	body["transition"] = row ? *row : Json(nullptr);
	return json_reply(body, 201);
}

//楽観ロック: version が今の version でなければ 409 version_mismatch
Reply update_transition(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string tid = path_param(ctx, "tid");
	const Json data = parse_body(ctx, *transition_update_schema());
	auto stmt = db.prepare(db::select_from(db::transitions()) + " WHERE (\"transitions\".\"id\" = ? AND \"transitions\".\"project_id\" = ?) LIMIT ?");
	stmt.bind_all(tid, pid, 1);
	const auto before = stmt.first([](const db::Row& row) { return db::read_row(row, db::transitions()); });
	if (!before) throw AppError::not_found();
	const Json& version = before->at("version");
	if (lapilli::json::js_number_value(version) != lapilli::json::js_number_value(data.at("version")))
		throw AppError::conflict("version_mismatch", Json{ { "current", version } });

	const Json* from_in = field(data, "from_layout_id");
	const Json* to_in = field(data, "to_layout_id");
	const Json* source_in = field(data, "source_object_id");
	const std::string from = from_in ? from_in->get<std::string>() : before->at("fromLayoutId").get<std::string>();
	const std::string to = to_in ? to_in->get<std::string>() : before->at("toLayoutId").get<std::string>();
	const std::optional<std::string> source = source_in ? optional_string(source_in) : optional_string(&before->at("sourceObjectId"));
	validate_transition_refs(db, pid, from, source, to);

	std::string set = "\"from_layout_id\" = ?, \"source_object_id\" = ?, \"to_layout_id\" = ?, \"version\" = ?, \"updated_at\" = ?";
	std::vector<const Json*> values;
	for (const char* key : { "trigger", "condition", "label", "ordinal" }) {
		const Json* v = field(data, key);
		if (!v) continue;
		set += std::string(", \"") + key + "\" = ?";
		values.push_back(v);
	}
	//版を条件に入れて書く。読んだ後に別の更新が入っていたら 1 行も当たらない
	auto update = db.prepare("UPDATE \"transitions\" SET " + set + " WHERE (\"transitions\".\"id\" = ? AND \"transitions\".\"version\" = ?) RETURNING \"id\"");
	int i = 1;
	update.bind_text(i++, from);
	bind_value(update, i++, source ? Json(*source) : Json(nullptr));
	update.bind_text(i++, to);
	update.bind_number(i++, lapilli::json::js_number_value(version) + 1);
	update.bind_text(i++, now_timestamp());
	for (const Json* v : values) bind_value(update, i++, *v);
	update.bind_text(i++, tid);
	update.bind_number(i++, lapilli::json::js_number_value(version));
	if (!run_transition_write(update)) {
		const auto now = select_by_id(db, db::transitions(), tid);
		if (!now) throw AppError::not_found();
		throw AppError::conflict("version_mismatch", Json{ { "current", now->at("version") } });
	}
	record_audit(db, { pid, "transition.update", "transition", tid, data });
	const auto row = select_by_id(db, db::transitions(), tid);
	return json_reply(row ? Json{ { "transition", *row } } : Json::object());
}

Reply delete_transition(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string tid = path_param(ctx, "tid");
	auto before = db.prepare("SELECT \"id\" FROM \"transitions\" WHERE (\"transitions\".\"id\" = ? AND \"transitions\".\"project_id\" = ?) LIMIT ?");
	before.bind_all(tid, pid, 1);
	if (!before.first([](const db::Row&) { return true; })) throw AppError::not_found();
	auto del = db.prepare("DELETE FROM \"transitions\" WHERE (\"transitions\".\"id\" = ? AND \"transitions\".\"project_id\" = ?)");
	del.bind_all(tid, pid);
	del.run();
	record_audit(db, { pid, "transition.delete", "transition", tid, std::nullopt });
	return json_reply(Json{ { "ok", true } });
}

// ── widgets (routes/widgets.ts + lib/apply-proposals.ts の applyObject) ─

std::shared_ptr<zod::ObjectSchema> widget_create_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "widget", enum_({ "button", "label", "list", "input", "image", "tab", "modal", "custom" }) },
		{ "label", string()->min(1)->max(200) },
		{ "action", default_(enum_({ "navigate", "submit", "toggle", "none" }), "none") },
	});
	return schema;
}

//ensureUiDomain: project の "UI" domain を返す (無ければ作る。同時に作られて一意に当たったら先に作られた方)
std::string ensure_ui_domain(Connection& db, const std::string& pid) {
	const auto find = [&]() {
		auto stmt = db.prepare("SELECT \"id\" FROM \"domains\" WHERE (\"domains\".\"project_id\" = ? AND \"domains\".\"name\" = ?) LIMIT ?");
		stmt.bind_all(pid, "UI", 1);
		return stmt.first([](const db::Row& row) { return std::string(row.text(0)); });
	};
	if (const auto id = find()) return *id;
	const std::string id = new_ulid();
	auto insert = db.prepare("INSERT INTO \"domains\" (\"id\", \"project_id\", \"name\", \"description\", \"color\", \"required_attrs\") VALUES (?, ?, ?, ?, ?, ?)");
	insert.bind_text(1, id);
	insert.bind_text(2, pid);
	insert.bind_text(3, "UI");
	insert.bind_text(4, "画面上に固定表示される UI 要素 (Screen Flow 既定ドメイン)");
	insert.bind_text(5, "#4f7cff");
	const Json attrs = Json::array({ Json{ { "name", "widget" }, { "type", "enum" },
		{ "enum", Json::array({ "button", "label", "list", "input", "image", "tab", "modal", "custom" }) } } });
	insert.bind_text(6, lapilli::json::stringify(attrs));
	try {
		insert.run();
	} catch (const std::runtime_error& e) {
		std::string message = e.what();
		std::transform(message.begin(), message.end(), message.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (message.find("unique") == std::string::npos && message.find("duplicate") == std::string::npos) throw;
		if (const auto existing = find()) return *existing;
		throw;
	}
	return id;
}

//UI 要素の仮置き: object + attrs (widget/label/action) + 配置を作る
Reply create_widget(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string lid = path_param(ctx, "lid");
	const Json data = parse_body(ctx, *widget_create_schema());
	{
		auto layout = db.prepare("SELECT \"id\" FROM \"layouts\" WHERE (\"layouts\".\"id\" = ? AND \"layouts\".\"project_id\" = ? AND \"layouts\".\"deleted_at\" IS NULL) LIMIT ?");
		layout.bind_all(lid, pid, 1);
		if (!layout.first([](const db::Row&) { return true; })) throw AppError::bad_request("proposal_layout_not_found");
	}
	const std::string domain_id = ensure_ui_domain(db, pid);
	const std::string oid = new_ulid();
	const std::string widget = data.at("widget").get<std::string>();
	std::string label = lapilli::text::js_trim(data.at("label").get<std::string>());
	if (label.empty()) label = widget;	//zod の min(1) を通った後なので、空になるのは空白だけのとき
	std::optional<double> last;
	{
		auto stmt = db.prepare("SELECT \"ordinal\" FROM \"layout_objects\" WHERE \"layout_objects\".\"layout_id\" = ? ORDER BY \"layout_objects\".\"ordinal\" DESC LIMIT ?");
		stmt.bind_all(lid, 1);
		last = stmt.first([](const db::Row& row) { return row.number(0); });
	}
	const std::string placement = new_ulid();
	in_transaction(db, [&] {
		auto object = db.prepare("INSERT INTO \"objects\" (\"id\", \"project_id\", \"domain_id\", \"label\", \"placeholder_shape\", \"placeholder_color\") "
			"VALUES (?, ?, ?, ?, ?, ?)");
		object.bind_all(oid, pid, domain_id, label, "plane", "#4f7cff");
		object.run();
		auto attrs = db.prepare("INSERT INTO \"object_attrs\" (\"id\", \"object_id\", \"key\", \"value\", \"inherited_from\", \"updated_at\") "
			"VALUES (default, ?, ?, ?, default, default), (default, ?, ?, ?, default, default), (default, ?, ?, ?, default, default)");
		attrs.bind_all(oid, "widget", lapilli::json::stringify(Json(widget)), oid, "label", lapilli::json::stringify(Json(label)), oid, "action",
			lapilli::json::stringify(data.at("action")));
		attrs.run();
		auto insert = db.prepare("INSERT INTO \"layout_objects\" (\"id\", \"layout_id\", \"object_id\", \"position\", \"rotation\", \"scale\", "
			"\"parent_layout_object_id\", \"lock_transform\", \"ordinal\", \"created_at\", \"updated_at\") VALUES (?, ?, ?, ?, ?, ?, default, default, ?, default, default)");
		insert.bind_all(placement, lid, oid, "[0,0,0]", "[0,0,0]", "[1,1,1]");
		insert.bind_number(7, (last ? *last : -1) + 1);
		insert.run();
	});
	Json meta = Json{ { "layout_id", lid } };
	for (auto it = data.begin(); it != data.end(); ++it) meta[it.key()] = it.value();
	record_audit(db, { pid, "widget.create", "layout_object", placement, meta });
	return json_reply(Json{ { "placement_id", placement } }, 201);
}

}

void check_transition_refs(Connection& db, const std::string& pid, const std::string& from, const std::optional<std::string>& source,
	const std::string& to) {
	validate_transition_refs(db, pid, from, source, to);
}
std::string require_ui_domain(Connection& db, const std::string& pid) { return ensure_ui_domain(db, pid); }

std::vector<portus::RouteDef> write_core_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string base = "/api/projects/{pid}";
	r.emplace_back("POST", base + "/domains", [&app](RequestContext& ctx) { return create_domain(app, ctx); });
	r.emplace_back("PATCH", base + "/domains/{did}", [&app](RequestContext& ctx) { return update_domain(app, ctx); });
	r.emplace_back("DELETE", base + "/domains/{did}", [&app](RequestContext& ctx) { return delete_domain(app, ctx); });
	r.emplace_back("POST", base + "/objects", [&app](RequestContext& ctx) { return create_object(app, ctx); });
	r.emplace_back("PATCH", base + "/objects/{oid}", [&app](RequestContext& ctx) { return update_object(app, ctx); });
	r.emplace_back("DELETE", base + "/objects/{oid}", [&app](RequestContext& ctx) { return delete_object(app, ctx); });
	r.emplace_back("PUT", base + "/objects/{oid}/attrs", [&app](RequestContext& ctx) { return replace_object_attrs(app, ctx); });
	r.emplace_back("POST", base + "/layouts", [&app](RequestContext& ctx) { return create_layout(app, ctx); });
	r.emplace_back("PATCH", base + "/layouts/{lid}", [&app](RequestContext& ctx) { return update_layout(app, ctx); });
	r.emplace_back("DELETE", base + "/layouts/{lid}", [&app](RequestContext& ctx) { return delete_layout(app, ctx); });
	r.emplace_back("PUT", base + "/layouts/{lid}/objects", [&app](RequestContext& ctx) { return replace_placements(app, ctx); });
	r.emplace_back("POST", base + "/layouts/{lid}/cameras", [&app](RequestContext& ctx) { return create_camera(app, ctx); });
	r.emplace_back("PATCH", base + "/layouts/{lid}/cameras/{cid}", [&app](RequestContext& ctx) { return update_camera(app, ctx); });
	r.emplace_back("DELETE", base + "/layouts/{lid}/cameras/{cid}", [&app](RequestContext& ctx) { return delete_camera(app, ctx); });
	r.emplace_back("POST", base + "/specs", [&app](RequestContext& ctx) { return create_spec(app, ctx); });
	r.emplace_back("PATCH", base + "/specs/{sid}", [&app](RequestContext& ctx) { return update_spec(app, ctx); });
	r.emplace_back("DELETE", base + "/specs/{sid}", [&app](RequestContext& ctx) { return delete_spec(app, ctx); });
	r.emplace_back("PUT", base + "/specs/{sid}/targets", [&app](RequestContext& ctx) { return replace_spec_targets(app, ctx); });
	r.emplace_back("PUT", base + "/specs/{sid}/acceptance", [&app](RequestContext& ctx) { return replace_spec_acceptance(app, ctx); });
	r.emplace_back("POST", base + "/transitions", [&app](RequestContext& ctx) { return create_transition(app, ctx); });
	r.emplace_back("PATCH", base + "/transitions/{tid}", [&app](RequestContext& ctx) { return update_transition(app, ctx); });
	r.emplace_back("DELETE", base + "/transitions/{tid}", [&app](RequestContext& ctx) { return delete_transition(app, ctx); });
	r.emplace_back("POST", base + "/layouts/{lid}/widgets", [&app](RequestContext& ctx) { return create_widget(app, ctx); });
	return r;
}

}
