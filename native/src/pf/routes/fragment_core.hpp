#pragma once
//段3: 仕様の断片 (spec-fragments) とスプリント (spec-sprints)
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> fragment_core_routes(const http::AppContext& app);

}
