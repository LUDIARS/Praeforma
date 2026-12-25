// Domain: scene-editing
#pragma once
#include <string>
#include <vector>
#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {
//シーンの地図: { scenes, unplacedSpecs }。scenes の項目は応答と同じ物に、解析元のシーン (anatomiaSceneId) を足した形
lapilli::Json load_scene_map(db::Connection& db, const std::string& pid);
std::vector<portus::RouteDef> scene_map_routes(const http::AppContext& app);
}
