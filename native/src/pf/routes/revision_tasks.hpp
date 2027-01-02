// Domain: live-review
#pragma once
//仕様修正タスク (ライブレビュー) のルート: /api/projects/{pid}/revision-tasks (routes/revision-tasks.ts の写し)
#include <string>
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

// 既存「シーンに反映」の編集者の判断を、読取投影でも共用する。
bool can_apply_revision_layout(const std::string& role);

std::vector<portus::RouteDef> revision_task_routes(const http::AppContext& app);

}
