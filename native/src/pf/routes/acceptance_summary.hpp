// Domain: acceptance-tracking
#pragma once
//受入状態の要約 (server/src/lib/acceptance-summary.ts、spec/feature/acceptance-summary.md PF-ACC-SUM-2)。DB から読んだ行だけを受ける純関数。
//個人情報 (triggered_by) と自由記述 (observed・error_message・log_excerpt) は入力にも出力にも持たない
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "lapilli/json.hpp"

namespace pf::routes {

struct AcceptanceRun {
	std::string id;
	std::string status;
	std::string started_at;	//ms までの ISO 文字列 (文字列の順が時刻の順)
	lapilli::Json finished_at;	//ISO 文字列か null
};

//started_at が最も新しい run。同時刻は id の大きい方。0 件なら nullptr
const AcceptanceRun* pick_latest_run(const std::vector<AcceptanceRun>& runs);

//{ total, passed, failed, blocked, pending }。pass → passed、fail → failed、error → blocked、それ以外 → pending
lapilli::Json tally_acceptance_results(const std::vector<std::string>& statuses);

//major.minor.patch。版がまだ無ければ "0.0.0"
std::string format_spec_version(const std::optional<std::array<std::string, 3>>& head);

//latest_statuses は最新の run の結果 (run が無ければ見ない)
lapilli::Json summarize_acceptance(const std::string& project_id, const std::vector<AcceptanceRun>& runs, const std::vector<std::string>& latest_statuses, const std::optional<std::array<std::string, 3>>& head);

}
