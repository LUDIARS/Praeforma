// Domain: spec-authoring
#pragma once
//段1: 中核の読み取り API (projects / members / domains / objects / layouts / transitions / specs の GET と /api/auth/me)
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> read_core_routes(const http::AppContext& app);

}
