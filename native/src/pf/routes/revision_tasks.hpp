// Domain: live-review
#pragma once
//仕様修正タスク (ライブレビュー) のルート: /api/projects/{pid}/revision-tasks (routes/revision-tasks.ts の写し)
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> revision_task_routes(const http::AppContext& app);

}
