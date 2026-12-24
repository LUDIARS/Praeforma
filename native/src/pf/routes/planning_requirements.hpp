// Domain: spec-authoring
#pragma once
//画面 (Unity)・Notion 同期に見せる仕様の要件 (lib/planning-requirements.ts の readPlanningRequirements)
#include <optional>
#include <string>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"

namespace pf::routes {

//PlanningRequirement[]。scene_guid があれば、その Unity シーンに登録した仕様だけ
lapilli::Json read_planning_requirements(db::Connection& db, const std::string& pid, const std::optional<std::string>& scene_guid = std::nullopt);

}
