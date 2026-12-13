#include "pf/http/middleware.hpp"

#include "pf/http/responses.hpp"
#include "pf/local_access.hpp"

namespace pf::http {

portus::Middleware no_store_responses() {
	return [](portus::RequestContext&, const portus::Next& next) -> portus::Reply {
		portus::Reply reply = next();
		reply.headers.emplace_back("cache-control", "no-store, max-age=0");
		reply.headers.emplace_back("cdn-cache-control", "no-store");
		reply.headers.emplace_back("cloudflare-cdn-cache-control", "no-store");
		reply.headers.emplace_back("pragma", "no-cache");
		reply.headers.emplace_back("expires", "0");
		return reply;
	};
}

portus::Middleware local_origin_guard(const AppConfig& config) {
	return [config](portus::RequestContext& ctx, const portus::Next& next) -> portus::Reply {
		if (config.local_mode) {
			if (const std::string* origin = ctx.headers.find("origin")) {
				if (!is_allowed_local_origin(*origin, config.public_url, config.port, config.additional_allowed_origins)) {
					return hono_json(portus::Json::object({ { "error", "local_origin_rejected" } }), 403);
				}
			} else if (requires_origin_header(ctx.method)) {
				//ブラウザの cross-site form POST などは Origin 無しで届く。認証の無い個人用モードでは通さない
				return hono_json(portus::Json::object({ { "error", "local_origin_required" } }), 403);
			}
		}
		return next();
	};
}

portus::Middleware local_cors(const AppConfig& config) {
	return [config](portus::RequestContext& ctx, const portus::Next& next) -> portus::Reply {
		const std::string origin = ctx.headers.get("origin");
		const bool allow = !config.local_mode
			|| is_allowed_local_origin(origin, config.public_url, config.port, config.additional_allowed_origins);
		portus::Reply reply = next();
		if (allow) reply.headers.emplace_back("access-control-allow-origin", config.local_mode ? origin : "*");
		if (config.local_mode) reply.headers.emplace_back("vary", "Origin");
		return reply;
	};
}

}
