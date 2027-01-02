// Domain: declared-frontend
//担当13: Pf の画面を MONAD の宣言で出す (/ui)。UX・仕様・シーンの 3 つと、各サービスのシーンの確認
#include <chrono>
#include <memory>

#include "pf/areas/a13_frontend/door.hpp"
#include "pf/areas/a13_frontend/site.hpp"
#include "pf/areas/areas.hpp"
#include "pf/auth/identity.hpp"
#include "pf/http/api.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::areas {

namespace {

constexpr std::size_t kMaxBody = std::size_t{ 64 } * 1024;

std::int64_t now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

//画面の口。認証と Origin の確かめは、ほかの API と同じ包みが行う
std::vector<portus::RouteDef> routes(const http::AppContext& app) {
	const auto door = std::make_shared<frontend::Door>(app, now_ms);
	std::vector<portus::RouteDef> out;
	for (const char* verb : { "connect", "sync", "act", "close" }) {
		out.emplace_back("POST", std::string("/ui/v1/") + verb, [door, verb = std::string(verb)](portus::RequestContext& ctx) -> portus::Reply {
			pf::routes::enforce_body_limit(ctx, kMaxBody);
			const frontend::Answer answer = door->handle(verb, http::request_json(ctx).value_or(lapilli::Json()), http::current_identity().user_id);
			return http::json_reply(answer.body, answer.status);
		});
	}
	return out;
}

//外枠は、web/dist と同じく個人用モードだけが配る。画面の中身を持たないので、認証の前に出す
void configure(portus::HttpServerOptions& options, const http::AppContext& app) {
	if (!app.config.local_mode || !app.repo_root) return;
	const std::filesystem::path ui = *app.repo_root / "ui";
	std::vector<portus::RouteDef> pages;
	pages.emplace_back("GET", "/ui", [](portus::RequestContext&) -> portus::Reply { return portus::Reply(308, "", { { "Location", "/ui/" } }); });
	pages.emplace_back("GET", "/ui/", [ui](portus::RequestContext&) -> portus::Reply { return frontend::serve_ui(ui, ""); });
	pages.emplace_back("GET", "/ui/{name}", [ui](portus::RequestContext& ctx) -> portus::Reply { return frontend::serve_ui(ui, http::path_param(ctx, "name")); });
	options.routes.insert(options.routes.begin(), std::make_move_iterator(pages.begin()), std::make_move_iterator(pages.end()));
}

}

Area declared_frontend() { return { .name = "13-declared-frontend", .routes = routes, .configure = configure }; }

}
