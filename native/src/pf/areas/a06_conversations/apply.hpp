// Domain: screen-flow
#pragma once
//lib/apply-proposals.ts: LLM の提案のうち、利用者が反映を押したものだけを既存の書き込みと同じ規則で保存する
#include <optional>
#include <string>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"

namespace pf::conversations {

struct Applied {
	double index = 0;
	std::string kind;
	std::string id;
};
struct ApplyResult {
	std::vector<Applied> applied;
	struct Failed {
		double index = 0;
		std::string error;
	};
	std::optional<Failed> failed;
	//{ applied: [...], failed: {...} | null }
	lapilli::Json to_json() const;
};

//proposals[index] (無ければ nullptr)
const lapilli::Json* proposal_at(const lapilli::Json& proposals, double index);
//順に反映する。1 つ失敗したらそこで止め、反映済みは残す
ApplyResult apply_proposals(db::Connection& db, const std::string& pid, const std::string& user_id, const lapilli::Json& proposals,
	const std::vector<double>& indices);

//"SF-" の番号の次 (既存の最大 + 1、3 桁)
std::string next_spec_code(const std::vector<std::string>& codes);

}
