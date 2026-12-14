#include "pf/http/app.hpp"

#include "pf/http/middleware.hpp"
#include "pf/http/responses.hpp"
#include "pf/http/static_web.hpp"
#include "pf/routes/read_core.hpp"

namespace pf::http {

portus::Json health_body(const AppContext& app) {
	const bool sqlite_storage = app.config.local_mode && app.config.local_storage == "sqlite";
	return portus::Json::object({
		{ "ok", true },
		{ "service", "praeforma" },
		{ "version", app.version },
		{ "port", app.config.port },
		{ "db", app.db.ok ? (sqlite_storage ? "sqlite" : "connected") : "down" },
		{ "storage", sqlite_storage ? "sqlite" : "postgres" },
		{ "db_error", app.db.error ? portus::Json(*app.db.error) : portus::Json(nullptr) },
		{ "localMode", app.config.local_mode },
	});
}

namespace {

//Hono は空の段を含むパス (末尾の "/" や "//") を API のルートに一致させない。GET なら SPA 側へ落ちる
bool has_empty_segment(const std::string& path) {
	return path.size() > 1 && (path.back() == '/' || path.find("//") != std::string::npos);
}

}

portus::HttpServerOptions make_server_options(const AppContext& app, const portus::Logger& log) {
	portus::HttpServerOptions options;
	options.log = log;
	options.middlewares = { no_store_responses(), local_origin_guard(app.config), local_cors(app.config), app_errors(log) };
	options.routes.emplace_back("GET", "/api/health", [app](portus::RequestContext&) -> portus::Reply {
		return hono_json(health_body(app));
	});
	const std::filesystem::path web_dist = app.repo_root ? *app.repo_root / "web" / "dist" : std::filesystem::path();
	for (auto& route : routes::read_core_routes(app)) {
		//空の段を含むパスは Node 版では API に当たらないので、静的配信 (SPA フォールバック) として返す
		auto handler = route.handler;
		route.handler = [handler, web_dist](portus::RequestContext& ctx) -> portus::Reply {
			if (has_empty_segment(ctx.path) && !web_dist.empty()) return serve_web(web_dist, ctx.path);
			return handler(ctx);
		};
		options.routes.push_back(std::move(route));
	}
	if (app.config.local_mode && app.repo_root) {
		for (auto& route : web_routes(*app.repo_root / "web" / "dist")) options.routes.push_back(std::move(route));
	}
	return options;
}

}
