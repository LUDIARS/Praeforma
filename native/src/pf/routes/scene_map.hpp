// Domain: scene-editing
#pragma once
#include <vector>
#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {
std::vector<portus::RouteDef> scene_map_routes(const http::AppContext& app);
}
