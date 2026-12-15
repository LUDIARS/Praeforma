#pragma once
//段3・4: 仕様の断片、スプリント、仕様の版と案の登録
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> fragment_core_routes(const http::AppContext& app);

}
