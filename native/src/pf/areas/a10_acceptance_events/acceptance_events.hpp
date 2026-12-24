// Domain: acceptance-tracking
#pragma once
//受け入れの run の event の受け取り・評価・終了 (server/src/routes/acceptance.ts の後半)
//  run の一覧・開始・結果は routes/acceptance.cpp。event の置き場はこの 3 本だけが使う
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::acceptance_events {

std::vector<portus::RouteDef> routes(const http::AppContext& app);

}
