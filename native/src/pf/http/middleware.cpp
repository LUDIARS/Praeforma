// Domain: native-server
#include "pf/http/middleware.hpp"

#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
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
		const auto add_allow_origin = [&](portus::Reply& reply) {
			if (allow) reply.headers.emplace_back("access-control-allow-origin", config.local_mode ? origin : "*");
		};
		if (ctx.method == "OPTIONS") {
			//hono/cors は OPTIONS をここで終える (preflight でなくても、表に無いパスでも)
			portus::Reply reply(204, "", { { "content-type", "text/plain; charset=UTF-8" } });	//型は @hono/node-server の既定
			add_allow_origin(reply);
			reply.headers.emplace_back("access-control-allow-methods", "GET,POST,PUT,PATCH,DELETE,OPTIONS");
			reply.headers.emplace_back("access-control-allow-headers", "content-type,authorization");
			reply.headers.emplace_back("vary", "Origin, Access-Control-Request-Headers");
			return reply;
		}
		portus::Reply reply = next();
		add_allow_origin(reply);
		//origin を関数で渡しているので、複数人モード ("*" を返す) でも Vary が付く
		reply.headers.emplace_back("vary", "Origin");
		return reply;
	};
}

portus::Middleware app_errors(portus::Logger log) {
	return [log](portus::RequestContext& ctx, const portus::Next& next) -> portus::Reply {
		try {
			return next();
		} catch (const AppError& e) {
			return json_reply(e.to_json(), e.status());
		} catch (const std::exception& e) {
			//値や SQL の引数は出さない (例外の文と経路だけ)
			log.error("[unhandled]", portus::Json::object({ { "path", ctx.path }, { "err", std::string(e.what()) } }));
			return json_reply(lapilli::Json{ { "error", "internal_error" } }, 500);
		}
	};
}

}
