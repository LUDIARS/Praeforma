// Domain: studio
#pragma once
//要件の提案と資料の取り込み (server/src/lib/llm.ts の suggestRequirements / ingestDocuments)
#include <optional>
#include <string>
#include <vector>

#include "lapilli/json.hpp"

namespace pf::studio {

struct SuggestInput {
	std::string project_name;
	std::string target_kind;	//domain / scene / transition
	std::string target_name;
	std::string target_description;	//無い・空なら書かない
	std::vector<std::string> existing_titles;
	std::string note;				//無い・空なら書かない
};
std::string suggest_prompt(const SuggestInput& input);
std::string ingest_prompt(const std::string& project_name, const std::string& material, const std::string& kind);

//モデルの出力 (JSON を取り出した後) を整える。形が違って Node 版が TypeError になるものは std::runtime_error (500 internal_error)
lapilli::Json suggested_requirements(const lapilli::Json& output);
lapilli::Json ingest_proposal(const lapilli::Json& output);

}
