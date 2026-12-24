// Domain: live-review
#include "pf/live_review/status.hpp"

namespace pf::live_review {

const std::vector<std::string>& status_names() {
	static const std::vector<std::string> names{ "open", "in_progress", "resolved", "rejected" };
	return names;
}

bool can_transition(const std::string& from, const std::string& to) {
	if (from == to) return false;
	if (to == "open") return true;
	if (from == "open") return to == "in_progress" || to == "rejected";
	if (from == "in_progress") return to == "resolved" || to == "rejected";
	return false;
}

std::optional<StatusState> plan_status(const StatusState& current, const std::optional<std::string>& requested, const std::string& now) {
	if (!requested || *requested == current.status) return current;
	if (!can_transition(current.status, *requested)) return std::nullopt;
	if (*requested == "resolved" || *requested == "rejected") return StatusState{ *requested, now };
	if (*requested == "open") return StatusState{ *requested, std::nullopt };
	return StatusState{ *requested, current.resolved_at };
}

}
