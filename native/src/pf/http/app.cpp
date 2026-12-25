// Domain: native-server
#include "pf/http/app.hpp"

#include "pf/areas/areas.hpp"
#include "pf/events/material.hpp"
#include "pf/http/middleware.hpp"
#include "pf/http/responses.hpp"
#include "pf/http/static_web.hpp"
#include "pf/routes/design_core.hpp"
#include "pf/routes/domain_definitions.hpp"
#include "pf/routes/manuals.hpp"
#include "pf/routes/acceptance.hpp"
#include "pf/routes/fragment_core.hpp"
#include "pf/routes/ux_design.hpp"
#include "pf/routes/scene_map.hpp"
#include "pf/routes/export.hpp"
#include "pf/routes/definition_todos.hpp"
#include "pf/routes/scene_editor.hpp"
#include "pf/routes/review_overlay.hpp"
#include "pf/routes/revision_tasks.hpp"
#include "pf/routes/read_core.hpp"
#include "pf/routes/write_core.hpp"

namespace pf::http {

portus::Json health_body(const AppContext& app) {
	return portus::Json::object({
		{ "ok", true },
		{ "service", "praeforma" },
		{ "version", app.version },
		{ "port", app.config.port },
		{ "db", app.db.ok && (!app.db_monitor || app.db_monitor->reachable()) ? "connected" : "down" },
		{ "storage", "postgres" },
		//繋がらない理由は main.cpp が起動時のログに出す。認証なしの口なので、接続先を含みうる文言は返さない (RULE_SRE.md §2.1)
		{ "localMode", app.config.local_mode },
	});
}

namespace {

//API の 1 ルートに、認証 (requireAuth) と材料の変更の通知を足す
portus::Handler api_handler(const AppContext& app, const portus::RouteDef& route) {
	const bool material = events::is_material_route(route.method, route.path);
	return [&app, material, handler = route.handler](portus::RequestContext& ctx) -> portus::Reply {
		auth::IdentityScope identity(auth::authenticate(ctx.headers.find("authorization"), app.token_verifier, app.config.local_mode));
		portus::Reply reply = handler(ctx);
		if (material && reply.status >= 200 && reply.status < 300) events::notify_material_change(ctx.params.at("pid").as_string());
		return reply;
	};
}

}

portus::HttpServerOptions make_server_options(const AppContext& app, const portus::Logger& log) {
	portus::HttpServerOptions options;
	options.log = log;
	//Node 版は全体の上限を持たず、ルートごとに bodyLimit で絞る (ビジュアルの登録は 5.3 MiB まで)。
	//全体の上限はそれより広くし、ルートの上限は各ルートで見る (routes/route_util の enforce_body_limit)
	options.max_body_bytes = 16 * 1024 * 1024;
	//Node 版は外の応答や CLI を待つ間もほかの要求に答える。C++ のハンドラは待つ間スレッドを塞ぐので、多めに持つ
	//  (Notion の手動同期は同時に 10 件まで、claude は 1 件 120 秒、参照資料の本文は 300 秒まで待つ)
	options.worker_threads = 48;
	//Hono と同じく、末尾の "/" や空の段を含むパスは別のパスとして扱い、HEAD は GET のルートで受ける
	options.routing.strict_paths = true;
	options.routing.head_uses_get = true;
	options.not_found = [](const portus::RequestHead&) { return hono_text("404 Not Found", 404); };
	options.middlewares = { no_store_responses(), local_origin_guard(app.config), local_cors(app.config), app_errors(log) };
	options.routes.emplace_back("GET", "/api/health", [app](portus::RequestContext&) -> portus::Reply {
		return hono_json(health_body(app));
	});
	const std::filesystem::path web_dist = app.repo_root ? *app.repo_root / "web" / "dist" : std::filesystem::path();
	std::vector<portus::RouteDef> api_routes = routes::read_core_routes(app);
	for (auto& route : routes::write_core_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::design_core_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::fragment_core_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::ux_design_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::domain_definition_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::manual_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::acceptance_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::scene_map_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::export_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::definition_todos_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::scene_editor_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::review_overlay_routes(app)) api_routes.push_back(std::move(route));
	for (auto& route : routes::revision_task_routes(app)) api_routes.push_back(std::move(route));
	for (const auto& area : areas::all()) {
		if (!area.routes) continue;
		for (auto& route : area.routes(app)) api_routes.push_back(std::move(route));
	}
	for (auto& route : api_routes) {
		route.handler = api_handler(app, route);
		options.routes.push_back(std::move(route));
	}
	//残り全部。GET は個人用モードなら静的配信 (SPA)、それ以外は 404。OPTIONS は local_cors が答える
	const bool serve = app.config.local_mode && app.repo_root;
	for (const char* method : { "GET", "POST", "PUT", "PATCH", "DELETE", "OPTIONS" }) {
		const bool web = serve && std::string_view(method) == "GET";
		options.routes.emplace_back(method, "/{rest:*}", [web_dist, web](portus::RequestContext& ctx) -> portus::Reply {
			return web ? serve_web(web_dist, ctx.path) : hono_text("404 Not Found", 404);
		});
	}
	for (const auto& area : areas::all()) {
		if (area.configure) area.configure(options, app);
	}
	return options;
}

}
