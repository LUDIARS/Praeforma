// Domain: live-review
#pragma once
#include "lapilli/json.hpp"
#include <vector>
#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {
std::string uri_component(std::string_view s);
lapilli::Json actio_implementation(const std::string& pid, const std::string& team, const lapilli::Json& specs, const lapilli::Json& scenarios);
std::string review_tela(const lapilli::Json& data, const std::string& frame_id);
std::vector<portus::RouteDef> review_overlay_routes(const http::AppContext& app);
}
