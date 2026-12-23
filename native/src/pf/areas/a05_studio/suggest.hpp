#pragma once
//要件の提案と資料の取り込み (server/src/lib/llm.ts の suggestRequirements / ingestDocuments)
#include <optional>
#include <string>
#include <string_view>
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

//extractJson: モデルの出力から最初の JSON ({...} か [...]) を取り出して読む。無ければ 502 llm_no_json、読めなければ 502 llm_bad_json
//  仮: 共用の generation::extract には reason が無く、数や対にならないサロゲートの読み方も JSON.parse と違う。共用の側がそろったら置き換える
lapilli::Json model_json(std::string_view output);

//モデルの出力 (JSON を取り出した後) を整える。形が違って Node 版が TypeError になるものは std::runtime_error (500 internal_error)
lapilli::Json suggested_requirements(const lapilli::Json& output);
lapilli::Json ingest_proposal(const lapilli::Json& output);

}
