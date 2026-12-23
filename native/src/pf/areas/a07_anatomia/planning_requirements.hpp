#pragma once
//画面 (Unity・Notion) に見せる仕様の要件 (lib/planning-requirements.ts の readPlanningRequirements)
//  Notion 同期 (担当04) も同じ関数を使う。まとめるときは、ここか共用の場所の 1 つにそろえる
#include <optional>
#include <string>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"

namespace pf::areas::a07 {

//PlanningRequirement[]。scene_guid があれば、その Unity シーンに登録した仕様だけ
lapilli::Json read_planning_requirements(db::Connection& db, const std::string& pid, const std::optional<std::string>& scene_guid = std::nullopt);

}
