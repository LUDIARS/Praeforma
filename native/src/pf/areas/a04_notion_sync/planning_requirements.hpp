#pragma once
//画面 (Unity・Notion) に見せる仕様の要件 (lib/planning-requirements.ts の readPlanningRequirements)
//  担当07 (PR #50) の a07_anatomia/planning_requirements と、名前空間と include の行のほかは同じ。まとめるときは 1 つにそろえる
#include <optional>
#include <string>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"

namespace pf::notion {

//PlanningRequirement[]。scene_guid があれば、その Unity シーンに登録した仕様だけ
lapilli::Json read_planning_requirements(db::Connection& db, const std::string& pid, const std::optional<std::string>& scene_guid = std::nullopt);

}
