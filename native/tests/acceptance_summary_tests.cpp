// Domain: acceptance-tracking
//受入状態の要約。入力と期待値は Node 版のテスト (acceptance-summary.test.ts)、確かめる決まりは augur.contracts.json の C-1〜C-4 と同じ
#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "check.hpp"
#include "pf/routes/acceptance_summary.hpp"

using namespace pf::routes;
using lapilli::Json;

namespace {

AcceptanceRun run(const char* id, const char* status, const char* started_at, Json finished_at = nullptr) { return { id, status, started_at, std::move(finished_at) }; }

std::string dump(const Json& value) { return lapilli::json::stringify(value); }

}

TEST_CASE("C-1: run が無ければ空、あれば started_at が最大、同時刻は id が最大の run") {
	CHECK(pick_latest_run({}) == nullptr);
	std::vector<AcceptanceRun> runs = {
		run("01A", "passed", "2026-09-01T00:00:00.000Z"),
		run("01C", "failed", "2026-09-03T00:00:00.000Z"),
		run("01B", "running", "2026-09-03T00:00:00.000Z"),
	};
	for (int i = 0; i < 3; ++i) {	//並びによらない
		const AcceptanceRun* latest = pick_latest_run(runs);
		CHECK(latest && latest->id == "01C");
		std::rotate(runs.begin(), runs.begin() + 1, runs.end());
	}
}

TEST_CASE("C-2: 件数の合計は入力の件数。pass・fail・error のほかは pending") {
	CHECK_EQ(dump(tally_acceptance_results({})), std::string(R"({"total":0,"passed":0,"failed":0,"blocked":0,"pending":0})"));
	CHECK_EQ(dump(tally_acceptance_results({ "pass", "pass", "fail", "error", "skip", "" })), std::string(R"({"total":6,"passed":2,"failed":1,"blocked":1,"pending":2})"));
}

TEST_CASE("C-3: run の件数が合い、run が無ければ結果は 0。個人情報と自由記述のキーを出さない") {
	//run が無いときに結果の行が渡っても数えない
	CHECK_EQ(dump(summarize_acceptance("p", {}, { "pass" }, std::nullopt)),
		std::string(R"({"projectId":"p","runs":{"total":0,"byStatus":{}},"latestRun":null,"results":{"total":0,"passed":0,"failed":0,"blocked":0,"pending":0},"specVersion":"0.0.0"})"));
	const std::vector<AcceptanceRun> runs = {
		run("01A", "passed", "2026-09-01T00:00:00.000Z", "2026-09-01T00:01:00.000Z"),
		run("01B", "passed", "2026-09-02T00:00:00.000Z", "2026-09-02T00:01:00.000Z"),
		run("01C", "failed", "2026-09-03T00:00:00.000Z", "2026-09-03T00:02:00.000Z"),
	};
	const std::string text = dump(summarize_acceptance("p", runs, { "pass", "fail" }, std::array<std::string, 3>{ "1", "2", "3" }));
	CHECK_EQ(text, std::string(R"({"projectId":"p","runs":{"total":3,"byStatus":{"passed":2,"failed":1}},"latestRun":{"id":"01C","status":"failed","startedAt":"2026-09-03T00:00:00.000Z","finishedAt":"2026-09-03T00:02:00.000Z","version":null},"results":{"total":2,"passed":1,"failed":1,"blocked":0,"pending":0},"specVersion":"1.2.3"})"));
	for (const char* key : { "triggeredBy", "triggered_by", "observed", "errorMessage", "error_message", "logExcerpt", "log_excerpt", "summary" }) {
		CHECK(text.find("\"" + std::string(key) + "\"") == std::string::npos);
	}
}

TEST_CASE("C-4: 版が無ければ 0.0.0、あれば major.minor.patch") {
	CHECK_EQ(format_spec_version(std::nullopt), std::string("0.0.0"));
	CHECK_EQ(format_spec_version(std::array<std::string, 3>{ "10", "0", "7" }), std::string("10.0.7"));
}

PF_TEST_MAIN()
