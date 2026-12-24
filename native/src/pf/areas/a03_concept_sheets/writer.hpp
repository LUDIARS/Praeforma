// Domain: concept-sheet
#pragma once
//Astra への依頼文 (lib/concept-sheet-prompt.ts)、出力の確認 (lib/concept-sheet-design-check.ts)、
//1 回だけ直させる流れ (lib/concept-sheet-writer.ts)
#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/areas/a03_concept_sheets/candidates.hpp"
#include "pf/areas/a03_concept_sheets/material.hpp"

namespace pf::concept_sheets {

using lapilli::Json;

struct Repair {
	std::vector<std::string> issues;
	std::string html;
};
struct PromptInput {
	std::string skill;
	const Material& material;
	const std::vector<SceneCandidate>& scenes;	//添付の順
	std::string instructions;
	Json previous;								//作り直すときの前回の紙面 (無ければ null)
	bool automatic = false;						//mode: 'auto'
	std::optional<Repair> repair;
};
std::string build_prompt(const PromptInput& input);
//Codex CLI の --output-schema
const Json& output_schema();

struct DesignCheck {
	enum class Kind { ok, insufficient, issues } kind = Kind::issues;
	Json design;	//ok のとき
	Repair repair;	//issues のとき
};
//image_labels: 画面の候補の名前 (添付の順)。catchcopy: UX/ゴールの文言 (空でなければ 1 字も変えずに載っていること)
DesignCheck check_output(const std::string& raw, const std::vector<std::string>& image_labels, const std::string& catchcopy);

struct AstraRequest {
	const std::string& prompt;
	const std::vector<SceneCandidate>& images;
	const Json& output_schema;
	std::string effort;
	std::chrono::milliseconds timeout;
};
struct AstraResponse {
	std::string text;
	std::string model;
};
using AstraRunner = std::function<AstraResponse(const AstraRequest&)>;

struct WriterInput {
	const Material& material;
	const std::vector<SceneCandidate>& candidates;
	std::string instructions;
	Json previous;
	bool automatic = false;
};
struct Written {
	Json design;
	std::string skill_digest;
	std::string model;
};
//repo_root の skills/concept-sheet/SKILL.md を規則にする。2 回とも通らなければ 422 concept_sheet_quality_check_failed
Written write_sheet(const std::filesystem::path& repo_root, const AstraRunner& run, const WriterInput& input);

}
