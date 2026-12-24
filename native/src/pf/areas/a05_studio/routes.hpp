// Domain: studio
#pragma once
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::studio {

///api/projects/{pid}/studio (server/src/routes/studio.ts)
std::vector<portus::RouteDef> studio_routes(const http::AppContext& app);
//POST …/ux-design/scenarios/{scenarioId}/proposals/{proposalId}/anatomia-evidence (server/src/routes/ux-design.ts)
portus::RouteDef evidence_route(const http::AppContext& app);

}
