// Domain: spec-authoring
#pragma once
//段3: 仕様・設計の群 (プロジェクトの制約・UX/Goal・データ設計・ビジュアル素材)
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> design_core_routes(const http::AppContext& app);

}
