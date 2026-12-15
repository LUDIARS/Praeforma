#pragma once
#include "pf/db/pg.hpp"
#include "lapilli/json.hpp"
#include <vector>
#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {
lapilli::Json seed_scene(db::Connection&, const std::string& pid, const std::string& lid, const std::string& name);
lapilli::Json scene_document(db::Connection&, const std::string& pid, const std::string& lid, const std::string& name);
std::vector<portus::RouteDef> scene_editor_routes(const http::AppContext& app);
}
