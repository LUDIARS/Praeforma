// Domain: acceptance-tracking
//担当10: 受け入れの event・評価・終了とブランチの写し (server/src/routes/acceptance.ts、branch-snapshot.ts)
#include "pf/areas/a10_acceptance_events/acceptance_events.hpp"
#include "pf/areas/a10_acceptance_events/branch_snapshot.hpp"
#include "pf/areas/areas.hpp"

namespace pf::areas {

namespace {

std::vector<portus::RouteDef> routes(const http::AppContext& app) {
	std::vector<portus::RouteDef> all = acceptance_events::routes(app);
	for (auto& route : branch_snapshot::routes(app)) all.push_back(std::move(route));
	return all;
}

}

Area acceptance_events() { return { .name = "10-acceptance-events", .routes = routes }; }

}
