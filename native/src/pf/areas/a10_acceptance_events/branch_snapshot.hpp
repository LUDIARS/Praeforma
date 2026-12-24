// Domain: acceptance-tracking
#pragma once
//各ブランチに置く設計データの写し (server/src/routes/branch-snapshot.ts、spec/feature/branch-snapshot.md)
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::branch_snapshot {

std::vector<portus::RouteDef> routes(const http::AppContext& app);

}
