#include "pf/routes/design_core.hpp"

#include <algorithm>
#include <cmath>

#include "lapilli/js_math.hpp"
#include <openssl/evp.h>
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/routes/data_design.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

///^[^\r\n]*$/ (m フラグ無し)
bool single_line(const std::string& text) { return text.find_first_of("\r\n") == std::string::npos; }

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

//router.use('*', requireAuth, requireRole(VIEW)) と project の存在確認 (制約・ビジュアル)。役割を返す
std::string enter_project(Connection& db, const std::string& pid) {
	const std::string role = require_role(db, pid, all_roles());
	require_live_project(db, pid);
	return role;
}

Reply list_constraints(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_project(db, pid);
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
	body["canEdit"] = has_role(constraint_edit_roles(), role);
	body["items"] = std::move(items);
	return json_reply(body);
}

Reply create_constraint(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_project(db, pid), constraint_edit_roles());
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
	require_edit(enter_project(db, pid), constraint_edit_roles());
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
	require_edit(enter_project(db, pid), constraint_edit_roles());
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

//--- データ設計 (routes/data-design.ts、db/data-design-persistence.ts) ---

const std::vector<std::string>& data_design_edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer", "programmer" };
	return roles;
}

Json snapshot(Json definition, const Json& revision, const Json& updated_at) {
	Json out = Json::object();
	out["definition"] = std::move(definition);
	out["revision"] = revision;
	out["updatedAt"] = updated_at;
	return out;
}

Json data_design_body(Json snap, bool can_edit) {
	Json issues = validate_data_design(snap.at("definition"));
	Json body = Json::object();
	body["snapshot"] = std::move(snap);
	body["canEdit"] = can_edit;
	body["issues"] = std::move(issues);
	return body;
}

Reply get_data_design(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = require_role(db, pid, all_roles());
	//projects に data_designs を left join する (行が無ければ document は null)
	auto stmt = db.prepare("SELECT \"data_designs\".\"definition\", \"data_designs\".\"revision\", \"data_designs\".\"updated_at\" FROM \"projects\" "
		"LEFT JOIN \"data_designs\" ON \"projects\".\"id\" = \"data_designs\".\"project_id\" "
		"WHERE (\"projects\".\"id\" = ? AND \"projects\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(pid, 1);
	static const db::Table shape{ "data_designs", {
		{ "definition", "definition", db::ColumnKind::jsonb },
		{ "revision", "revision", db::ColumnKind::integer },
		{ "updatedAt", "updated_at", db::ColumnKind::timestamptz },
	} };
	const auto row = stmt.first([](const db::Row& r) { return db::read_row(r, shape); });
	if (!row) throw AppError::not_found("project_not_found");
	Json snap;
	if (row->at("definition").is_null() && row->at("revision").is_null() && row->at("updatedAt").is_null()) {
		snap = snapshot(Json{ { "schemaVersion", 1 }, { "datasets", Json::array() } }, Json(0), Json(nullptr));
	} else {
		const zod::Result parsed = zod::safe_parse(data_design_schema(), &row->at("definition"));
		if (!parsed.success()) throw AppError::internal("data_design_invalid_storage");
		snap = snapshot(*parsed.data, row->at("revision"), row->at("updatedAt"));
	}
	return json_reply(data_design_body(std::move(snap), has_role(data_design_edit_roles(), role)));
}

Reply put_data_design(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, data_design_edit_roles());
	enforce_body_limit(ctx, 1'048'576);
	require_live_project(db, pid);
	const Json data = parse_body(ctx, save_data_design_schema(), "invalid_data_design");
	const Json& definition = data.at("definition");
	const auto expected = data.at("expectedRevision").get<std::int64_t>();
	Json issues = validate_data_design(definition);
	for (const Json& i : issues)
		if (i.at("severity") == "error") throw AppError::bad_request("invalid_data_design", Json{ { "issues", issues } });
	//初回は作る (ON CONFLICT で 0 行なら競合)、2 回目からは版一致で置き換える
	const std::string now = now_timestamp();
	const std::string json = lapilli::json::stringify(definition);
	const std::string actor = local_identity().user_id;
	std::size_t changes = 0;
	if (expected == 0) {
		auto insert = db.prepare("INSERT INTO data_designs (project_id, definition, revision, updated_by, created_at, updated_at) "
			"SELECT id, ?::jsonb, 1, ?, ?, ? FROM projects WHERE id = ? AND deleted_at IS NULL ON CONFLICT(project_id) DO NOTHING RETURNING project_id");
		insert.bind_all(json, actor, now, now, pid);
		insert.for_each([&](const db::Row&) { ++changes; });
	} else {
		auto update = db.prepare("UPDATE data_designs SET definition = ?::jsonb, revision = ?, updated_by = ?, updated_at = ? "
			"WHERE project_id = ? AND revision = ? AND EXISTS (SELECT 1 FROM projects WHERE id = data_designs.project_id AND deleted_at IS NULL) "
			"RETURNING project_id");
		update.bind_text(1, json);
		update.bind_int64(2, expected + 1);
		update.bind_text(3, actor);
		update.bind_text(4, now);
		update.bind_text(5, pid);
		update.bind_int64(6, expected);
		update.for_each([&](const db::Row&) { ++changes; });
	}
	if (changes != 1) {
		require_live_project(db, pid);
		throw AppError::conflict("data_design_revision_conflict");
	}
	const auto revision = expected + 1;
	record_audit(db, { pid, "data_design.save", "data_design", pid,
		Json{ { "revision", revision }, { "datasetCount", definition.at("datasets").size() } } });
	Json body = Json::object();
	body["snapshot"] = snapshot(definition, Json(revision), Json(now));
	body["canEdit"] = true;
	body["issues"] = std::move(issues);
	return json_reply(body);
}

//--- ビジュアル素材 (routes/project-visuals.ts、db/project-visual-*.ts、lib/concept-sheet-input.ts) ---

constexpr double kVisualLabelMax = 60, kVisualNoteMax = 1000, kVisualsPerProject = 30;
constexpr std::size_t kSceneImageMaxBytes = 4 * 1024 * 1024;
//Math.ceil(SCENE_IMAGE_MAX_BYTES * 4 / 3) + 64
constexpr std::size_t kDataUrlMaxLength = (kSceneImageMaxBytes * 4 + 2) / 3 + 64;

const std::vector<std::string>& visual_edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer" };
	return roles;
}

zod::ObjectSchema::Shape visual_fields() {
	using namespace zod;
	return {
		{ "kind", enum_({ "key_visual", "concept_art", "screenshot" }) },
		{ "label", string()->trim()->min(1)->max(kVisualLabelMax)->regex(single_line) },
		{ "note", default_(string()->trim()->max(kVisualNoteMax), "") },
	};
}

const zod::Schema& visual_create_schema() {
	static const auto schema = [] {
		auto shape = visual_fields();
		shape.emplace_back("featured", zod::default_(zod::boolean(), false));
		shape.emplace_back("dataUrl", zod::string()->max(static_cast<double>(kDataUrlMaxLength)));
		return zod::object(shape)->strict();
	}();
	return *schema;
}

const zod::Schema& visual_update_schema() {
	static const auto schema = [] {
		auto shape = visual_fields();
		shape.emplace_back("featured", zod::boolean());
		shape.emplace_back("expectedRevision", zod::number()->int_()->min(1)->max(2'147'483'646));
		return zod::object(shape)->strict();
	}();
	return *schema;
}

int base64_value(char c) {
	if (c >= 'A' && c <= 'Z') return c - 'A';
	if (c >= 'a' && c <= 'z') return c - 'a' + 26;
	if (c >= '0' && c <= '9') return c - '0' + 52;
	if (c == '+') return 62;
	if (c == '/') return 63;
	return -1;
}

struct SceneImage {
	std::string mime_type;
	std::string digest;
	std::size_t byte_size = 0;
};

//decodeSceneImage: /^data:(image\/(?:png|jpeg|webp));base64,([A-Za-z0-9+/]+=*)$/ を Buffer.from(…, 'base64') で戻し、
//空なら 400、4 MiB を超えれば 413、先頭の印が種類と合わなければ 400
SceneImage decode_scene_image(const std::string& data_url) {
	std::string mime;
	for (const char* type : { "image/png", "image/jpeg", "image/webp" }) {
		const std::string prefix = std::string("data:") + type + ";base64,";
		if (data_url.compare(0, prefix.size(), prefix) == 0) mime = type;
	}
	if (mime.empty()) throw AppError::bad_request("invalid_scene_image");
	const std::size_t start = std::string("data:").size() + mime.size() + std::string(";base64,").size();
	std::size_t end = start;
	while (end < data_url.size() && base64_value(data_url[end]) >= 0) ++end;
	std::size_t pad = end;
	while (pad < data_url.size() && data_url[pad] == '=') ++pad;
	if (end == start || pad != data_url.size()) throw AppError::bad_request("invalid_scene_image");
	//余りの 1 文字 (6 bit) は捨て、2・3 文字は 1・2 byte にする
	std::string bytes;
	bytes.reserve((end - start) * 3 / 4);
	unsigned buffer = 0;
	int bits = 0;
	for (std::size_t i = start; i < end; ++i) {
		buffer = (buffer << 6) | static_cast<unsigned>(base64_value(data_url[i]));
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			bytes.push_back(static_cast<char>((buffer >> bits) & 0xff));
		}
	}
	if (bytes.empty()) throw AppError::bad_request("invalid_scene_image");
	if (bytes.size() > kSceneImageMaxBytes) throw AppError("scene_image_too_large", 413);
	const auto at = [&](std::size_t i) { return i < bytes.size() ? static_cast<unsigned char>(bytes[i]) : -1; };
	bool signature;
	if (mime == "image/png") signature = at(0) == 0x89 && at(1) == 0x50 && at(2) == 0x4e && at(3) == 0x47;
	else if (mime == "image/jpeg") signature = at(0) == 0xff && at(1) == 0xd8 && at(2) == 0xff;
	else signature = at(0) == 0x52 && at(1) == 0x49 && at(2) == 0x46 && at(3) == 0x46 && at(8) == 0x57 && at(9) == 0x45 && at(10) == 0x42 && at(11) == 0x50;
	if (!signature) throw AppError::bad_request("invalid_scene_image");
	unsigned char hash[EVP_MAX_MD_SIZE];
	unsigned int length = 0;
	if (EVP_Digest(bytes.data(), bytes.size(), hash, &length, EVP_sha256(), nullptr) != 1) throw std::runtime_error("sha256 failed");
	static constexpr char kHex[] = "0123456789abcdef";
	std::string digest;
	for (unsigned int i = 0; i < length; ++i) {
		digest += kHex[hash[i] >> 4];
		digest += kHex[hash[i] & 0xf];
	}
	return { mime, digest, bytes.size() };
}

//toProjectVisual (画像の中身を除く)
Json to_visual(const Json& row) {
	Json out = Json::object();
	for (const char* key : { "id", "kind", "label", "note", "featured", "mimeType", "byteSize", "digest", "revision", "createdAt", "updatedAt" })
		out[key] = row.at(key);
	return out;
}

//findProjectVisual: 削除済みの印の行は読まない
std::optional<Json> find_visual(Connection& db, const std::string& pid, const std::string& id) {
	auto stmt = db.prepare(db::select_from(db::project_visuals()) + " WHERE (\"project_visuals\".\"project_id\" = ? AND "
		"\"project_visuals\".\"id\" = ? AND \"project_visuals\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(pid, id, 1);
	return stmt.first([](const db::Row& row) { return db::read_row(row, db::project_visuals()); });
}

//0 件更新の理由を分ける: 別プロジェクト・存在しない・削除済みなら 404、版が違うなら 409
AppError visual_missing_or_conflict(Connection& db, const std::string& pid, const std::string& id) {
	auto stmt = db.prepare("SELECT \"id\" FROM \"project_visuals\" WHERE (\"project_visuals\".\"id\" = ? AND \"project_visuals\".\"project_id\" = ? "
		"AND \"project_visuals\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(id, pid, 1);
	return stmt.first([](const db::Row&) { return true; }) ? AppError::conflict("visual_revision_conflict") : AppError::not_found("visual_not_found");
}

//その行を使う企画概要書の版があるか (版の visual_refs は [{visualId, …}])
constexpr const char* kVisualUsedByVersion = "SELECT 1 FROM concept_sheet_versions v, jsonb_array_elements(v.visual_refs) r "
	"WHERE v.project_id = project_visuals.project_id AND r->>'visualId' = project_visuals.id";

Reply list_visuals(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_project(db, pid);
	auto stmt = db.prepare(db::select_from(db::project_visuals()) + " WHERE (\"project_visuals\".\"project_id\" = ? AND "
		"\"project_visuals\".\"deleted_at\" IS NULL) ORDER BY \"project_visuals\".\"created_at\" asc, \"project_visuals\".\"id\" asc");
	stmt.bind_all(pid);
	Json items = Json::array();
	stmt.for_each([&](const db::Row& row) { items.push_back(to_visual(db::read_row(row, db::project_visuals()))); });
	Json body = Json::object();
	body["canEdit"] = has_role(visual_edit_roles(), role);
	body["max"] = kVisualsPerProject;
	body["items"] = std::move(items);
	return json_reply(body);
}

Reply get_visual(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	enter_project(db, pid);
	const auto row = find_visual(db, pid, path_param(ctx, "id"));
	if (!row) throw AppError::not_found("visual_not_found");
	Json visual = to_visual(*row);
	visual["dataUrl"] = row->at("dataUrl");
	return json_reply(Json{ { "visual", visual } });
}

Reply create_visual(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_project(db, pid), visual_edit_roles());
	//bodyLimit の onError は AppError('scene_image_too_large', 413) を投げる
	if (ctx.body.size() > kDataUrlMaxLength + 16 * 1024) throw AppError("scene_image_too_large", 413);
	const Json data = parse_body(ctx, visual_create_schema(), "invalid_visual");
	const SceneImage image = decode_scene_image(data.at("dataUrl").get<std::string>());
	const std::string id = new_ulid();
	const std::string now = now_timestamp();
	const std::string actor = local_identity().user_id;
	//1 プロジェクトの上限 (削除済みの印の行は数えない) を 1 文の中で確かめて足す
	std::size_t changes = 0;
	db.exec("BEGIN");
	try {
		auto insert = db.prepare("INSERT INTO project_visuals(id,project_id,kind,label,note,featured,mime_type,byte_size,digest,data_url,revision,created_by,created_at,updated_at) "
			"SELECT ?::text,p.id,?::text,?::text,?::text,?::boolean,?::text,?::integer,?::text,?::text,1,?::text,?::timestamptz,?::timestamptz "
			"FROM projects p WHERE p.id=? AND p.deleted_at IS NULL "
			"AND (SELECT count(*) FROM project_visuals WHERE project_id=? AND deleted_at IS NULL) < ? RETURNING id");
		insert.bind_all(id, data.at("kind").get<std::string>(), data.at("label").get<std::string>(), data.at("note").get<std::string>(),
			data.at("featured").get<bool>(), image.mime_type);
		insert.bind_int64(7, static_cast<std::int64_t>(image.byte_size));
		insert.bind_text(8, image.digest);
		insert.bind_text(9, data.at("dataUrl").get<std::string>());
		insert.bind_text(10, actor);
		insert.bind_text(11, now);
		insert.bind_text(12, now);
		insert.bind_text(13, pid);
		insert.bind_text(14, pid);
		insert.bind_int64(15, static_cast<std::int64_t>(kVisualsPerProject));
		insert.for_each([&](const db::Row&) { ++changes; });
		db.exec("COMMIT");
	} catch (...) {
		try {
			db.exec("ROLLBACK");
		} catch (...) {
		}
		throw;
	}
	if (changes != 1) {
		require_live_project(db, pid);
		throw AppError("visual_limit_reached", 422, Json{ { "max", kVisualsPerProject } });
	}
	record_audit(db, { pid, "project_visual.create", "project_visual", id,
		Json{ { "kind", data.at("kind") }, { "bytes", image.byte_size } } });
	const auto row = find_visual(db, pid, id);
	if (!row) throw AppError::internal("visual_not_saved");
	return json_reply(Json{ { "visual", to_visual(*row) } }, 201);
}

Reply update_visual(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_project(db, pid), visual_edit_roles());
	const Json data = parse_body(ctx, visual_update_schema(), "invalid_visual");
	const std::string id = path_param(ctx, "id");
	const auto expected = data.at("expectedRevision").get<std::int64_t>();
	auto update = db.prepare("UPDATE \"project_visuals\" SET \"kind\" = ?, \"label\" = ?, \"note\" = ?, \"featured\" = ?, \"revision\" = ?, "
		"\"updated_at\" = ? WHERE (\"project_visuals\".\"id\" = ? AND \"project_visuals\".\"project_id\" = ? AND "
		"\"project_visuals\".\"deleted_at\" IS NULL AND \"project_visuals\".\"revision\" = ?) RETURNING \"id\"");
	update.bind_all(data.at("kind").get<std::string>(), data.at("label").get<std::string>(), data.at("note").get<std::string>(),
		data.at("featured").get<bool>());
	update.bind_int64(5, expected + 1);
	update.bind_text(6, now_timestamp());
	update.bind_text(7, id);
	update.bind_text(8, pid);
	update.bind_int64(9, expected);
	if (!update.first([](const db::Row&) { return true; })) throw visual_missing_or_conflict(db, pid, id);
	record_audit(db, { pid, "project_visual.update", "project_visual", id,
		Json{ { "revision", expected + 1 }, { "kind", data.at("kind") }, { "featured", data.at("featured") } } });
	const auto row = find_visual(db, pid, id);
	if (!row) throw AppError::not_found("visual_not_found");
	return json_reply(Json{ { "visual", to_visual(*row) } });
}

Reply delete_visual(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_project(db, pid), visual_edit_roles());
	const auto raw = hono_query(ctx.raw_query, "expectedRevision");
	const double expected = raw ? lapilli::js_math::js_to_number(*raw) : std::nan("");
	if (!std::isfinite(expected) || std::trunc(expected) != expected || expected < 1) throw AppError::bad_request("expected_revision_required");
	const std::string id = path_param(ctx, "id");
	//版が使っていれば削除済みの印を付け (soft)、使っていなければ行を消す (hard)。2 文を 1 つの取引で流す
	const std::string now = now_timestamp();
	std::size_t soft = 0, hard = 0;
	db.exec("BEGIN");
	try {
		auto mark = db.prepare(std::string("UPDATE project_visuals SET deleted_at=?, updated_at=?, revision=revision+1 "
			"WHERE id=? AND project_id=? AND revision=? AND deleted_at IS NULL AND EXISTS (") + kVisualUsedByVersion + ") RETURNING id");
		mark.bind_all(now, now, id, pid);
		bind_number(mark, 5, expected);
		mark.for_each([&](const db::Row&) { ++soft; });
		auto del = db.prepare(std::string("DELETE FROM project_visuals WHERE id=? AND project_id=? AND revision=? AND deleted_at IS NULL "
			"AND NOT EXISTS (") + kVisualUsedByVersion + ") RETURNING id");
		del.bind_all(id, pid);
		bind_number(del, 3, expected);
		del.for_each([&](const db::Row&) { ++hard; });
		db.exec("COMMIT");
	} catch (...) {
		try {
			db.exec("ROLLBACK");
		} catch (...) {
		}
		throw;
	}
	if (soft != 1 && hard != 1) throw visual_missing_or_conflict(db, pid, id);
	record_audit(db, { pid, "project_visual.delete", "project_visual", id,
		Json{ { "revision", static_cast<std::int64_t>(expected) }, { "keptForVersions", soft == 1 } } });
	return json_reply(Json{ { "deleted", true } });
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
	r.emplace_back("GET", base + "/data-design", [&app](RequestContext& ctx) { return get_data_design(app, ctx); });
	r.emplace_back("PUT", base + "/data-design", [&app](RequestContext& ctx) { return put_data_design(app, ctx); });
	r.emplace_back("GET", base + "/visuals", [&app](RequestContext& ctx) { return list_visuals(app, ctx); });
	r.emplace_back("POST", base + "/visuals", [&app](RequestContext& ctx) { return create_visual(app, ctx); });
	r.emplace_back("GET", base + "/visuals/{id}", [&app](RequestContext& ctx) { return get_visual(app, ctx); });
	r.emplace_back("PUT", base + "/visuals/{id}", [&app](RequestContext& ctx) { return update_visual(app, ctx); });
	r.emplace_back("DELETE", base + "/visuals/{id}", [&app](RequestContext& ctx) { return delete_visual(app, ctx); });
	return r;
}

}
