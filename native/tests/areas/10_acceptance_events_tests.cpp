// Domain: acceptance-tracking
//受け入れの event の評価と、ブランチの写しの中身・比較を、Node で作った期待値と突き合わせる。
//期待値は native/tools/gen-10-acceptance-events.mjs で作り直す
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "check.hpp"
#include "lapilli/json.hpp"
#include "pf/areas/a10_acceptance_events/event_buffer.hpp"
#include "pf/areas/a10_acceptance_events/snapshot_files.hpp"
#include "pf/areas/a10_acceptance_events/snapshot_git.hpp"
#include "pf/areas/a10_acceptance_events/v8_json_error.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"

using lapilli::Json;
using namespace pf;

namespace {

const Json& fixtures() {
	static const Json data = [] {
		std::ifstream in(std::string(PF_TEST_FIXTURES) + "/10-acceptance-events.json", std::ios::binary);
		std::stringstream text;
		text << in.rdbuf();
		return Json::parse(text.str());
	}();
	return data;
}

std::vector<acceptance_events::BufferedEvent> events_of(const Json& list) {
	std::vector<acceptance_events::BufferedEvent> events;
	for (const Json& e : list) events.push_back({ e.at(0).get<std::string>(), e.at(1).get<double>() });
	return events;
}

//JSON.stringify した文字列を値に戻す
Json js(const Json& text) { return *json::js_parse_body(text.get<std::string>()); }

}

TEST_CASE("evalPattern matches Node") {
	std::size_t thrown = 0;
	for (const Json& c : fixtures().at("evaluated")) {
		const auto events = events_of(fixtures().at("events").at(c.at(0).get<std::string>()));
		const std::string expression = c.at(1).get<std::string>();
		Json actual;
		try {
			const auto r = acceptance_events::eval_pattern(events, expression);
			actual = Json::array({ r.status, r.observed ? Json(lapilli::json::stringify(*r.observed)) : Json(),
				r.error_message ? Json(json::utf16_to_json(*r.error_message)) : Json() });
		} catch (const std::runtime_error&) {
			++thrown;
		}
		if (actual != c.at(2)) std::fprintf(stderr, "events=%s expression=%s\n", c.at(0).dump().c_str(), expression.c_str());
		CHECK_EQ(actual.dump(), c.at(2).dump());
	}
	CHECK(thrown > 10);
}

TEST_CASE("a run keeps the last 5000 events") {
	acceptance_events::EventBuffers buffers;
	CHECK_EQ(buffers.append("r", {}), std::size_t{0});
	std::vector<acceptance_events::BufferedEvent> many;
	for (int i = 1; i <= 5001; ++i) many.push_back({ "e" + std::to_string(i), static_cast<double>(i) });
	CHECK_EQ(buffers.append("r", many), std::size_t{5000});
	CHECK_EQ(buffers.get("r").front().name, std::string("e2"));
	CHECK_EQ(buffers.append("r", { { "last", 9 } }), std::size_t{5000});
	CHECK_EQ(buffers.get("r").front().name, std::string("e3"));
	CHECK_EQ(buffers.get("r").back().name, std::string("last"));
	CHECK_EQ(buffers.append("other", { { "x", 1 } }), std::size_t{1});
	buffers.clear("r");
	CHECK_EQ(buffers.get("r").size(), std::size_t{0});
	CHECK_EQ(buffers.get("other").size(), std::size_t{1});
}

TEST_CASE("stableJson matches Node") {
	for (const Json& c : fixtures().at("stable")) CHECK_EQ(branch_snapshot::stable_json(js(c.at(0))), c.at(1).get<std::string>());
}

TEST_CASE("snapshot files and the comparison match Node") {
	const auto files = branch_snapshot::build_snapshot_files(fixtures().at("model"), "1.2.3");
	const Json& expected = fixtures().at("files");
	CHECK_EQ(files.size(), expected.size());
	for (std::size_t i = 0; i < files.size(); ++i) {
		CHECK_EQ(files[i].path, expected[i].at("path").get<std::string>());
		CHECK_EQ(files[i].content, expected[i].at("content").get<std::string>());
	}
	for (const Json& c : fixtures().at("compared")) {
		std::map<std::string, std::string> branch;
		for (const auto& [path, content] : c.at(0).items()) branch[path] = content.get<std::string>();
		CHECK_EQ(lapilli::json::stringify(branch_snapshot::compare_snapshot(files, branch)), c.at(1).get<std::string>());
	}
}

TEST_CASE("the branch list matches Node") {
	for (const Json& c : fixtures().at("lists")) {
		Json actual = Json::array();
		for (const auto& b : branch_snapshot::parse_branch_list(c.at(0).get<std::string>()))
			actual.push_back(Json{ { "name", b.name }, { "commit", b.commit }, { "updatedAt", b.updated_at } });
		CHECK_EQ(actual.dump(), c.at(1).dump());
	}
}

TEST_CASE("a folder that git cannot read is an error, not an empty list") {
	const auto dir = std::filesystem::temp_directory_path() / "pf-no-such-repository";
	std::string error;
	try {
		branch_snapshot::list_branches(dir);
	} catch (const http::AppError& e) {
		error = e.error();
	}
	CHECK_EQ(error, std::string("git_failed:for-each-ref"));
	CHECK_THROWS(branch_snapshot::read_snapshot_at(dir, "HEAD"));
	CHECK_THROWS(branch_snapshot::read_snapshot_at(dir, std::string(40, 'a')));
}

PF_TEST_MAIN()
