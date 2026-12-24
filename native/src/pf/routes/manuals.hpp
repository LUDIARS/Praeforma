// Domain: spec-authoring
#pragma once
//段3・4: 機能マニュアル (routes/manuals.ts)。材料の一覧、文書の読み取り・生成・保存。
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> manual_routes(const http::AppContext& app);

}
