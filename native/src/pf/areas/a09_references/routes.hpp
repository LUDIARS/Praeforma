// Domain: reference-materials
#pragma once
//担当09 のルート (群ごとに 1 つのファイル)。area.cpp が集める
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::references {

void add_reference_routes(std::vector<portus::RouteDef>& routes, const http::AppContext& app);
void add_feedback_routes(std::vector<portus::RouteDef>& routes, const http::AppContext& app);
void add_asset_routes(std::vector<portus::RouteDef>& routes, const http::AppContext& app);

}
