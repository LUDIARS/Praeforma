// Domain: project-access
#pragma once
//projects / members の書き込み (server/src/routes/projects.ts)。読み取りは routes/read_core
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::areas::a01 {

std::vector<portus::RouteDef> project_routes(const http::AppContext& app);

//updateSchema の anatomia_repo: /^[A-Za-z0-9][A-Za-z0-9._-]*(\/[A-Za-z0-9][A-Za-z0-9._-]*)?$/
bool is_anatomia_repo(const std::string& text);

}
