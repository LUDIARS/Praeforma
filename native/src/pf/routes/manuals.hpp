#pragma once
//段3: 機能マニュアル (routes/manuals.ts) のうち Claude を呼ばないもの
//  材料の一覧、マニュアルの一覧・1 件 (根拠の新しさ)、レビューした文書の保存。生成 (POST /generate) は Node に残す
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> manual_routes(const http::AppContext& app);

}
