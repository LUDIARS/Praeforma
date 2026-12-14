#pragma once
//段2: 中核の書き込み API (今は domains の POST / PATCH / DELETE)
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> write_core_routes(const http::AppContext& app);

}
