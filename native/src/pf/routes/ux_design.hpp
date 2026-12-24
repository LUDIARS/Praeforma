// Domain: spec-authoring
#pragma once
#include "pf/zod/zod.hpp"
//段3・4: UX 設計 (routes/ux-design.ts)。解析の候補作成を含む。Anatomia の根拠の記録は areas/a05_studio。
//  シナリオ・ユースケース・キャンバス (画像解析の候補の反映を含む)・境界の判断・根拠の記録と、作業面の読み取り
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

zod::SchemaPtr design_canvas_schema();
lapilli::Json review_workspace(db::Connection& db, const std::string& pid, const std::string& sid);
std::vector<portus::RouteDef> ux_design_routes(const http::AppContext& app);

}
