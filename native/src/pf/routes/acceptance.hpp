// Domain: acceptance-tracking
#pragma once
//段3: 受け入れの run (routes/acceptance.ts) と受入状態の要約
//  run の一覧・1 件・開始、結果の送信、要約。event の受け取り・評価・終了は areas/a10_acceptance_events
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> acceptance_routes(const http::AppContext& app);

}
