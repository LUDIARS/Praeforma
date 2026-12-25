// Domain: reference-materials
//アセット: /api/projects/{pid}/assets (server/src/routes/assets.ts、storage/source.ts の仮の保存先)
#include "pf/areas/a09_references/routes.hpp"

#include <chrono>

#include "pf/areas/a09_references/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/net/outbound.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::references {

using namespace pf::http;
using portus::Reply;
using portus::RequestContext;

namespace {

const std::vector<std::string>& upload_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer" };
	return roles;
}

const zod::Schema& create_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "name", string()->min(1)->max(200) },
		{ "kind", enum_({ "image", "sprite", "model-3d", "unity-prefab", "particle", "other" }) },
		{ "mime_type", nullish(string()->max(200)) },
		{ "meta", optional(record(unknown())) },
	});
	return *schema;
}

const zod::Schema& presign_schema() {
	using namespace zod;
	static const auto schema = object({ { "filename", string()->min(1)->max(255) }, { "content_type", string()->min(1)->max(200) } });
	return *schema;
}

const zod::Schema& link_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "object_id", string()->min(1) },
		{ "platform", enum_({ "web", "webgl", "unity", "2d-web" }) },
		{ "asset_id", string()->min(1) },
		{ "transform_override", nullish(record(unknown())) },
	});
	return *schema;
}

void require_asset(db::Connection& db, const std::string& pid, const std::string& aid) {
	if (!routes::in_project(db, "assets", pid, aid)) throw AppError::not_found();
}

Reply list_assets(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, all_roles());
	const std::string kind = query_param(ctx, "kind");
	auto stmt = lease->prepare(db::select_from(db::assets()) + " WHERE (\"project_id\" = ? AND \"deleted_at\" IS NULL"
		+ (kind.empty() ? "" : " AND \"kind\" = ?") + ") ORDER BY \"name\" ASC");
	stmt.bind_text(1, pid);
	if (!kind.empty()) stmt.bind_text(2, kind);
	Json items = Json::array();
	stmt.for_each([&](const db::Row& row) { items.push_back(db::read_row(row, db::assets())); });
	return json_reply(Json{ { "items", std::move(items) } });
}

//行だけを先に作る。保存先は PATCH で決まるまで pending://
Reply create_asset(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, upload_roles());
	const Json data = routes::parse_body(ctx, create_schema(), "bad_body");
	const std::string aid = new_ulid();
	auto insert = lease->prepare("INSERT INTO \"assets\" (\"id\", \"project_id\", \"name\", \"kind\", \"mime_type\", \"storage_url\", \"meta\", "
		"\"uploaded_by\") VALUES (?, ?, ?, ?, ?, ?, ?, ?)");
	insert.bind_text(1, aid);
	insert.bind_text(2, pid);
	bind_prepared(insert, 3, data.at("name"));
	bind_prepared(insert, 4, data.at("kind"));
	bind_prepared(insert, 5, value_or(data, "mime_type", nullptr));
	insert.bind_text(6, "pending://" + aid);
	bind_jsonb(insert, 7, value_or(data, "meta", Json::object()));
	insert.bind_text(8, current_identity().user_id);
	insert.run();
	record_audit(*lease, { pid, "asset.create", "asset", aid, Json{ { "name", data.at("name") }, { "kind", data.at("kind") } } });
	return json_reply(wrapped("asset", select_by_id(*lease, db::assets(), aid)), 201);
}

//StubStorageSource#presignUpload。path の値は解いたまま入れる (符号化するのは filename だけ)
Reply presign_asset(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid"), aid = path_param(ctx, "aid");
	auto lease = open_db(app);
	require_role(*lease, pid, upload_roles());
	const Json data = routes::parse_body(ctx, presign_schema(), "bad_body");
	require_asset(*lease, pid, aid);
	const auto expires = std::chrono::system_clock::now() + std::chrono::hours(1);
	return json_reply(Json{
		{ "url", app.config.public_url + "/api/projects/" + pid + "/assets/" + aid + "/upload-stub" },
		{ "method", "PUT" },
		{ "headers", Json{ { "content-type", data.at("content_type") } } },
		{ "storage_url", "stub://" + pid + "/" + aid + "/" + net::encode_uri_component(data.at("filename").get<std::string>()) },
		{ "expires_at", db::iso_from_ms(std::chrono::duration_cast<std::chrono::milliseconds>(expires.time_since_epoch()).count()) },
	});
}

//!body.storage_url (JS の真偽)
bool has_storage_url(const std::optional<Json>& body) {
	if (!body || !body->is_object()) return false;
	const auto it = body->find("storage_url");
	if (it == body->end() || it->is_null()) return false;
	if (it->is_boolean()) return it->get<bool>();
	if (it->is_number()) return lapilli::json::js_number_value(*it) != 0;
	return !it->is_string() || !it->get_ref<const std::string&>().empty();
}

//保存が終わった知らせ。Node 版は本文の形を検査しないので、値は node-postgres と同じ文字列化で渡す
Reply finalize_asset(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid"), aid = path_param(ctx, "aid");
	require_role(*lease, pid, upload_roles());
	const auto body = request_json(ctx);
	if (!has_storage_url(body)) throw AppError::bad_request("storage_url_required");
	require_asset(*lease, pid, aid);
	auto update = lease->prepare("UPDATE \"assets\" SET \"storage_url\" = ?, \"size_bytes\" = ?, \"checksum_sha256\" = ?, \"updated_at\" = ? "
		"WHERE (\"id\" = ? AND \"project_id\" = ?)");
	bind_prepared(update, 1, body->at("storage_url"));
	bind_prepared(update, 2, value_or(*body, "size_bytes", nullptr));
	bind_prepared(update, 3, value_or(*body, "checksum_sha256", nullptr));
	update.bind_text(4, now_timestamp());
	update.bind_text(5, aid);
	update.bind_text(6, pid);
	update.run();
	Json meta = Json::object();
	if (body->contains("size_bytes")) meta["size_bytes"] = body->at("size_bytes");
	record_audit(*lease, { pid, "asset.finalize", "asset", aid, std::move(meta) });
	return json_reply(wrapped("asset", select_by_id(*lease, db::assets(), aid)));
}

Reply delete_asset(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid"), aid = path_param(ctx, "aid");
	require_role(*lease, pid, upload_roles());
	require_asset(*lease, pid, aid);
	auto update = lease->prepare("UPDATE \"assets\" SET \"updated_at\" = ?, \"deleted_at\" = ? WHERE (\"id\" = ? AND \"project_id\" = ?)");
	update.bind_text(1, now_timestamp());
	update.bind_text(2, now_timestamp());
	update.bind_text(3, aid);
	update.bind_text(4, pid);
	update.run();
	record_audit(*lease, { pid, "asset.delete", "asset", aid, std::nullopt });
	return json_reply(Json{ { "ok", true } });
}

//object と platform の組に 1 つ。消してから入れ、トランザクションにはしない (入れるのに失敗すると結び付けは消えたまま。Node 版と同じ)
Reply link_asset(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, upload_roles());
	const Json data = routes::parse_body(ctx, link_schema(), "bad_body");
	const std::string object_id = data.at("object_id").get<std::string>(), platform = data.at("platform").get<std::string>();
	if (!routes::in_project(*lease, "objects", pid, object_id)) throw AppError::bad_request("object_not_in_project");
	if (!routes::in_project(*lease, "assets", pid, data.at("asset_id").get<std::string>())) throw AppError::bad_request("asset_not_in_project");
	auto remove = lease->prepare("DELETE FROM \"object_assets\" WHERE (\"object_id\" = ? AND \"platform\" = ?)");
	remove.bind_text(1, object_id);
	remove.bind_text(2, platform);
	remove.run();
	auto insert = lease->prepare("INSERT INTO \"object_assets\" (\"object_id\", \"platform\", \"asset_id\", \"transform_override\") VALUES (?, ?, ?, ?)");
	insert.bind_text(1, object_id);
	insert.bind_text(2, platform);
	bind_prepared(insert, 3, data.at("asset_id"));
	bind_jsonb(insert, 4, value_or(data, "transform_override", nullptr));
	insert.run();
	record_audit(*lease, { pid, "object_asset.link", "object_asset", object_id + ":" + platform, Json{ { "asset_id", data.at("asset_id") } } });
	return json_reply(Json{ { "ok", true } });
}

Reply upload_stub(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	require_role(*lease, path_param(ctx, "pid"), upload_roles());
	return json_reply(Json{ { "message", "StubStorageSource: upload はサポートされない。 MinIO/S3 adapter で差し替えてください" } }, 501);
}

}

void add_asset_routes(std::vector<portus::RouteDef>& r, const AppContext& app) {
	const std::string base = "/api/projects/{pid}/assets";
	r.emplace_back("GET", base, [&app](RequestContext& ctx) { return list_assets(app, ctx); });
	r.emplace_back("POST", base, [&app](RequestContext& ctx) { return create_asset(app, ctx); });
	r.emplace_back("PUT", base + "/links", [&app](RequestContext& ctx) { return link_asset(app, ctx); });
	r.emplace_back("POST", base + "/{aid}/presign", [&app](RequestContext& ctx) { return presign_asset(app, ctx); });
	r.emplace_back("PATCH", base + "/{aid}", [&app](RequestContext& ctx) { return finalize_asset(app, ctx); });
	r.emplace_back("DELETE", base + "/{aid}", [&app](RequestContext& ctx) { return delete_asset(app, ctx); });
	r.emplace_back("PUT", base + "/{aid}/upload-stub", [&app](RequestContext& ctx) { return upload_stub(app, ctx); });
}

}
