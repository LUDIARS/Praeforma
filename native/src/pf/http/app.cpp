#include "pf/http/app.hpp"

#include "pf/http/middleware.hpp"
#include "pf/http/responses.hpp"
#include "pf/http/static_web.hpp"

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

portus::HttpServerOptions make_server_options(const AppContext& app) {
	portus::HttpServerOptions options;
	options.middlewares = { no_store_responses(), local_origin_guard(app.config), local_cors(app.config) };
	options.routes.emplace_back("GET", "/api/health", [app](portus::RequestContext&) -> portus::Reply {
		return hono_json(health_body(app));
	});
	if (app.config.local_mode && app.repo_root) {
		for (auto& route : web_routes(*app.repo_root / "web" / "dist")) options.routes.push_back(std::move(route));
	}
	return options;
}

}
