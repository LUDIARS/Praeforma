#pragma once
//段3: 仕様・設計の群 (今はプロジェクトの制約と UX/Goal)
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> design_core_routes(const http::AppContext& app);

}
