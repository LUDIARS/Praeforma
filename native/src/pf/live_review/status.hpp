// Domain: live-review
#pragma once
//PF-LR-3: 仕様修正タスクの状態の表 (shared/live-review.ts の canTransitionRevisionTask と lib/revision-task-status.ts)
#include <optional>
#include <string>
#include <vector>

namespace pf::live_review {

//REVISION_TASK_STATUSES (一覧の件数のキーの順もこの順)
const std::vector<std::string>& status_names();

//open → in_progress | rejected、in_progress → resolved | rejected、どこからでも open へ戻せる。同じ状態は遷移ではない
bool can_transition(const std::string& from, const std::string& to);

struct StatusState {
	std::string status;
	std::optional<std::string> resolved_at;
	bool operator==(const StatusState&) const = default;
};

//planRevisionStatus: 次の状態と resolved_at。許されない遷移なら空。
//  要求が無い・今と同じなら変えない。resolved / rejected は now を入れ、open は消す
std::optional<StatusState> plan_status(const StatusState& current, const std::optional<std::string>& requested, const std::string& now);

}
