// Domain: concept-sheet
#pragma once
//材料 (lib/concept-sheet-sources.ts) と鮮度 (lib/concept-sheet-freshness.ts)、自動更新の対象 (lib/concept-sheet-auto-targets.ts)
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"

namespace pf::concept_sheets {

using lapilli::Json;

struct Material {
	std::string project_name;
	std::string catchcopy;
	Json ux;					//{ target, experience, story, emotions, design, goal }
	Json planning_constraints;	//[{ title, detail }] (作った順)
	Json cores;					//[{ name, value }] (localeCompare の順)
	Json specs;					//[{ title, category, status }] (コード順、100 件まで)
	std::int64_t revision = 0;
	std::string digest;
	std::string spec_digest;
};

//project が無ければ 404 project_not_found
Material read_material(db::Connection& db, const std::string& project_id);
//UX が全部空なら 422 concept_sheet_ux_empty
void assert_material_present(const Material& material);

struct VisualNow {
	std::string kind, label, note;
	bool deleted = false;
};
struct FreshnessBasis {
	std::string ux_digest, spec_digest;
	std::map<std::string, VisualNow> visuals;
};
//refs は版の visualRefs を全部並べた配列
FreshnessBasis read_freshness_basis(db::Connection& db, const std::string& project_id, const Json& refs);
//"current" / "outdated"
const char* freshness_of(const Json* source, const Json& refs, const FreshnessBasis& basis);

//rows の payload.visualRefs を 1 本に並べる (flatMap)
Json all_visual_refs(const std::vector<Json>& rows);
//自動更新 ON で古くなったシートの id (古く作った順)
std::vector<std::string> find_outdated_auto_sheets(db::Connection& db, const std::string& project_id);
//そういうシートを持つプロジェクト。削除済みのプロジェクトは飛ばす
std::vector<std::string> find_projects_with_outdated_auto_sheets(db::Connection& db);

}
