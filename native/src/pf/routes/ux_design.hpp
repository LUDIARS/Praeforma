#pragma once
//段3: UX 設計 (routes/ux-design.ts) のうち、外のサービス (Claude・Anatomia) を呼ばないもの
//  シナリオ・ユースケース・キャンバス (画像解析の候補の反映を含む)・境界の判断・根拠の記録と、作業面の読み取り
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> ux_design_routes(const http::AppContext& app);

}
