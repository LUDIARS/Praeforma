//routes/unity-scene-specs.ts + lib/unity-scene-specs.ts。Unity パッケージ (SceneRequirementsApi.cs) が使う
#include "pf/areas/a07_anatomia/unity_scene_specs.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>
#include <vector>

#include "lapilli/text.hpp"
#include "pf/areas/a07_anatomia/planning_requirements.hpp"
#include "pf/areas/a07_anatomia/routes.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::areas::a07 {

using lapilli::Json;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

bool is_scene_path(const std::string& path) {
	//大文字小文字を分けないのは ASCII だけ (JS の i は、128 以上の文字を ASCII へ畳まない)
	const std::string lower = lapilli::text::ascii_lower(path);
	const std::size_t root = lower.starts_with("assets/") ? 7 : lower.starts_with("packages/") ? 9 : 0;
	constexpr std::string_view extension = ".unity";
	if (root == 0 || lower.size() <= root + extension.size() || !lower.ends_with(extension)) return false;
	//正規表現の "." は U+2028・U+2029 にも当たらない
	if (path.find("\xE2\x80\xA8") != std::string::npos || path.find("\xE2\x80\xA9") != std::string::npos) return false;
	if (std::any_of(path.begin(), path.end(), [](char c) { return c == '\\' || static_cast<unsigned char>(c) < 0x20; })) return false;
	for (std::size_t start = 0; start <= path.size();) {
		const std::size_t end = std::min(path.find('/', start), path.size());
		const std::string_view part = std::string_view(path).substr(start, end - start);
		if (part.empty() || part == "." || part == "..") return false;
		start = end + 1;
	}
	return true;
}

std::string scene_guid(const std::string& guid) {
	const std::string lower = lapilli::text::ascii_lower(guid);
	const bool hex = lower.size() == 32 && lower.find_first_not_of("0123456789abcdef") == std::string::npos;
	if (!hex || lower.find_first_not_of('0') == std::string::npos) throw AppError::bad_request("invalid_scene_guid");
	return lower;
}

namespace {

const zod::Schema& bind_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "scenePath", refine(string()->min(1)->max(1024), [](const Json& path) { return is_scene_path(path.get<std::string>()); }, "Invalid input") },
	})->strict();
	return *schema;
}

bool is_safe_integer(double n) { return std::trunc(n) == n && std::fabs(n) <= 9007199254740991.0; }

//ルータの use: 役割 (全員) → 本文の上限 → 削除されていない project
std::string authorize(db::Connection& db, const RequestContext& ctx, const std::string& pid) {
	std::string role = require_role(db, pid, all_roles());
	if (ctx.method != "GET" && ctx.method != "HEAD") routes::enforce_body_limit(ctx, 8192);
	routes::require_live_project(db, pid);
	return role;
}

Reply read_scene(const AppContext& app, RequestContext& ctx) {
	auto db = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	const std::string role = authorize(*db, ctx, pid);
	const Page page = parse_pagination(ctx);
	if (!is_safe_integer(page.limit) || !is_safe_integer(page.offset)) throw AppError::bad_request("invalid_page");
	const std::string guid = scene_guid(path_param(ctx, "guid"));

	Json bindings = Json::array();
	auto links = db->prepare("SELECT spec_id,scene_path FROM unity_scene_specs WHERE project_id=? AND scene_guid=? ORDER BY spec_id");
	links.bind_all(pid, guid);
	links.for_each([&](const db::Row& row) {
		bindings.push_back(Json{ { "specId", std::string(row.text(0)) }, { "scenePath", std::string(row.text(1)) } });
	});
	//Node 版は 3 つの読み取りを並べて走らせる。登録と仕様の間に解除が挟まっても、登録に無い仕様は返さない
	std::set<std::string> bound;
	for (const Json& binding : bindings) bound.insert(binding.at("specId").get<std::string>());
	Json specs = Json::array();
	for (Json& spec : read_planning_requirements(*db, pid, guid))
		if (bound.count(spec.at("id").get<std::string>())) specs.push_back(std::move(spec));

	Json fragments = Json::array();
	bool more = false;
	auto pending = db->prepare("SELECT f.id,f.content,f.implementation_state FROM spec_fragments f WHERE f.project_id=?\n"
		"      AND NOT EXISTS (SELECT 1 FROM spec_reconstruction_fragments r WHERE r.fragment_id=f.id)\n"
		"      ORDER BY f.created_at DESC,f.id DESC LIMIT ? OFFSET ?");
	pending.bind_all(pid, page.limit + 1, page.offset);
	pending.for_each([&](const db::Row& row) {
		if (static_cast<double>(fragments.size()) >= page.limit) {
			more = true;
			return;
		}
		fragments.push_back(Json{ { "id", std::string(row.text(0)) }, { "content", std::string(row.text(1)) }, { "implementationState", std::string(row.text(2)) } });
	});

	Json body = Json::object();
	body["projectId"] = pid;
	body["sceneGuid"] = guid;
	body["bindings"] = std::move(bindings);
	body["specs"] = std::move(specs);
	body["fragments"] = std::move(fragments);
	body["hasMore"] = more;
	body["canEdit"] = routes::has_role(edit_roles(), role);
	return json_reply(body);
}

Reply bind_spec(const AppContext& app, RequestContext& ctx) {
	auto db = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	routes::require_edit(authorize(*db, ctx, pid), edit_roles());
	const auto body = request_json(ctx);
	const Json none(nullptr);
	const auto input = zod::safe_parse(bind_schema(), body ? &*body : &none);
	if (!input.success()) throw AppError::bad_request("invalid_scene_path");
	const std::string guid = scene_guid(path_param(ctx, "guid")), spec = path_param(ctx, "specId");
	auto find = db->prepare("SELECT id FROM specs WHERE project_id=? AND id=? AND deleted_at IS NULL");
	find.bind_all(pid, bindable(spec));
	if (!find.first([](const db::Row&) { return true; })) throw AppError::not_found("spec_not_found");
	routes::in_transaction(*db, [&] {
		std::size_t affected = 0;
		auto insert = db->prepare("INSERT INTO unity_scene_specs(project_id,scene_guid,spec_id,scene_path)\n"
			"      SELECT project_id,?,id,? FROM specs WHERE project_id=? AND id=? AND deleted_at IS NULL\n"
			"      ON CONFLICT(project_id,scene_guid,spec_id) DO UPDATE SET scene_path=excluded.scene_path RETURNING spec_id");
		insert.bind_all(guid, input.data->at("scenePath").get<std::string>(), pid, spec);
		insert.for_each([&](const db::Row&) { ++affected; });
		if (affected != 1) throw AppError::conflict("spec_version_conflict");
	});
	return json_reply(Json{ { "ok", true } });
}

Reply unbind_spec(const AppContext& app, RequestContext& ctx) {
	auto db = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	routes::require_edit(authorize(*db, ctx, pid), edit_roles());
	const std::string guid = scene_guid(path_param(ctx, "guid")), spec = path_param(ctx, "specId");
	auto remove = db->prepare("DELETE FROM unity_scene_specs WHERE project_id=? AND scene_guid=? AND spec_id=?");
	remove.bind_all(pid, guid, bindable(spec));
	remove.run();
	return json_reply(Json{ { "ok", true } });
}

}

std::vector<portus::RouteDef> unity_scene_spec_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string scene = "/api/projects/{pid}/unity-scene-specs/{guid}";
	r.emplace_back("GET", scene, [&app](RequestContext& ctx) { return read_scene(app, ctx); });
	r.emplace_back("PUT", scene + "/{specId}", [&app](RequestContext& ctx) { return bind_spec(app, ctx); });
	r.emplace_back("DELETE", scene + "/{specId}", [&app](RequestContext& ctx) { return unbind_spec(app, ctx); });
	return r;
}

}
