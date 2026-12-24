// Domain: studio
//担当05: 要件定義モードと UX の Anatomia の根拠 (server/src/routes/studio.ts、ux-design.ts の anatomia-evidence、lib/anatomia-graph/)
#include "pf/areas/a05_studio/routes.hpp"
#include "pf/areas/areas.hpp"

namespace pf::areas {

namespace {

std::vector<portus::RouteDef> routes(const http::AppContext& app) {
	auto out = studio::studio_routes(app);
	out.push_back(studio::evidence_route(app));
	return out;
}

}

Area studio() { return { .name = "05-studio", .routes = routes }; }

}
