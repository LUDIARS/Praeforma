// Domain: concept-sheet
#pragma once
//企画概要書を 1 回作って版を 1 つ足す (lib/concept-sheet-generation.ts)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "pf/areas/a03_concept_sheets/candidates.hpp"
#include "pf/areas/a03_concept_sheets/material.hpp"
#include "pf/areas/a03_concept_sheets/writer.hpp"
#include "pf/auth/identity.hpp"
#include "pf/http/app.hpp"

namespace pf::concept_sheets {

struct GenerationPlan {
	std::string project_id;
	std::string sheet_id;
	std::int64_t expected_revision = 0;
	std::string kind;	//create / regenerate / auto
	std::vector<SceneCandidate> candidates;
	Material material;
	std::string instructions;
	Json previous;		//前回の紙面 (無ければ null)
	auth::Identity actor;
};

//自動更新の書き手。監査と版の created_by に残る
const auth::Identity& auto_update_actor();

//最新版を土台にした作り直しの計画 (候補は前回のもの、紙面は前回のもの)
GenerationPlan plan_from_latest(db::Connection& db, const std::string& project_id, const std::string& sheet_id, const std::string& kind,
	const std::string& instructions, const auth::Identity& actor, std::optional<std::int64_t> expected_revision = std::nullopt);

//DB の接続は、CLI を待つ間は持たない
void run_generation(const http::AppContext& app, const GenerationPlan& plan, const AstraRunner& run);

}
