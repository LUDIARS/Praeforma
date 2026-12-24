// Domain: acceptance-tracking
#include "pf/routes/acceptance_summary.hpp"

#include <utility>

#include "lapilli/text.hpp"

namespace pf::routes {

using lapilli::Json;

const AcceptanceRun* pick_latest_run(const std::vector<AcceptanceRun>& runs) {
	const AcceptanceRun* latest = nullptr;
	for (const AcceptanceRun& run : runs) {
		if (!latest || run.started_at > latest->started_at ||
			(run.started_at == latest->started_at && lapilli::text::js_compare(run.id, latest->id) > 0)) {
			latest = &run;
		}
	}
	return latest;
}

Json tally_acceptance_results(const std::vector<std::string>& statuses) {
	double passed = 0, failed = 0, blocked = 0, pending = 0;
	for (const std::string& status : statuses) {
		if (status == "pass") ++passed;
		else if (status == "fail") ++failed;
		else if (status == "error") ++blocked;
		else ++pending;
	}
	Json tally = Json::object();
	tally["total"] = Json(static_cast<double>(statuses.size()));
	tally["passed"] = Json(passed);
	tally["failed"] = Json(failed);
	tally["blocked"] = Json(blocked);
	tally["pending"] = Json(pending);
	return tally;
}

std::string format_spec_version(const std::optional<std::array<std::string, 3>>& head) {
	return head ? (*head)[0] + "." + (*head)[1] + "." + (*head)[2] : "0.0.0";
}

Json summarize_acceptance(const std::string& project_id, const std::vector<AcceptanceRun>& runs, const std::vector<std::string>& latest_statuses, const std::optional<std::array<std::string, 3>>& head) {
	Json by_status = Json::object();
	for (const AcceptanceRun& run : runs) by_status[run.status] = Json(by_status.value(run.status, 0.0) + 1);
	const AcceptanceRun* latest = pick_latest_run(runs);
	Json body = Json::object();
	body["projectId"] = project_id;
	body["runs"] = Json{ { "total", Json(static_cast<double>(runs.size())) }, { "byStatus", std::move(by_status) } };
	body["latestRun"] = nullptr;
	if (latest) {
		Json run = Json::object();
		run["id"] = latest->id;
		run["status"] = latest->status;
		run["startedAt"] = latest->started_at;
		run["finishedAt"] = latest->finished_at;
		run["version"] = nullptr;
		body["latestRun"] = std::move(run);
	}
	body["results"] = tally_acceptance_results(latest ? latest_statuses : std::vector<std::string>());
	body["specVersion"] = format_spec_version(head);
	return body;
}

}
