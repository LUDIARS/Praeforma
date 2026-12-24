// Domain: screen-flow
#pragma once
//担当07 のルートと、その範囲で共有する小さな部品
#include <string>
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::areas::a07 {

//routes/anatomia.ts: GET /anatomia/domains、GET /anatomia/scene-proposals、POST /anatomia/match
std::vector<portus::RouteDef> anatomia_routes(const http::AppContext& app);
//routes/domain-definitions.ts のうち PUT /domain-definitions/:did
std::vector<portus::RouteDef> domain_definition_save_routes(const http::AppContext& app);
//routes/unity-scene-specs.ts: GET /:guid、PUT・DELETE /:guid/:specId
std::vector<portus::RouteDef> unity_scene_spec_routes(const http::AppContext& app);

//['owner', 'planner']
const std::vector<std::string>& edit_roles();

}
