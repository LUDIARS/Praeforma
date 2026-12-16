#include "check.hpp"
#include "lapilli/one_shot.hpp"
#include "lapilli/text.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/generation.hpp"

using namespace pf::routes::generation;

TEST_CASE("manual: 同じ project と全体 2 件の両方を制限し、例外後にも解除する") {
	Active active;
	constexpr auto busy = "manual_generation_busy";
	Guard first(active, "a", busy, 2);
	CHECK_THROWS(Guard(active, "a", busy, 2));
	try {
		Guard second(active, "b", busy, 2);
		CHECK_THROWS(Guard(active, "c", busy, 2));
		throw pf::http::AppError("manual_generation_timeout", 504);
	} catch (const pf::http::AppError& e) {
		CHECK_EQ(e.status(), 504);
	}
	Guard next(active, "b", busy, 2);
	CHECK(active.projects.size() == 2);
}

TEST_CASE("Windows の模擬 CLI を日本語と空白のある場所から解決し、空引数も保つ") {
	namespace shot = lapilli::one_shot;
	const std::string folder = R"(C:\試験\模擬 CLI\)";
	const std::string script = folder + R"(node_modules\@anthropic-ai\claude-code\cli.js)";
	const std::string node = R"(C:\Program Files\nodejs\node.exe)";
	shot::ExecutableLookup lookup;
	lookup.windows = true;
	lookup.path_list = R"(C:\Program Files\nodejs)";
	lookup.is_file = [&](const std::string& path) {
		return path == script || lapilli::text::ascii_lower(path) == lapilli::text::ascii_lower(node);
	};
	shot::PrepareOptions options;
	options.policy = shot::Policy::allow_node_entry;
	options.lookup = lookup;
	options.env = shot::EnvList{{"ANTHROPIC_API_KEY", "fixture"}};
	const auto launch = shot::prepare(folder + "claude", {"-p", "--model", "claude-fixture", "--tools", ""}, options);
	CHECK_EQ(lapilli::text::ascii_lower(launch.file), lapilli::text::ascii_lower(node));
	const std::vector<std::string> expected{script, "-p", "--model", "claude-fixture", "--tools", ""};
	CHECK(launch.args == expected);
	CHECK(launch.env.empty());
}

PF_TEST_MAIN()
