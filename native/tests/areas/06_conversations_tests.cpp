// Domain: screen-flow
//会話とドメイン候補のうち、DB と CLI の要らない部分。期待値は native/tools/gen-06-conversations.mjs が Node 版の実装から作る
#include <concepts>
#include <fstream>
#include <sstream>

#include "check.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a06_conversations/apply.hpp"
#include "pf/areas/a06_conversations/js_value.hpp"
#include "pf/areas/a06_conversations/prompt.hpp"
#include "pf/areas/a06_conversations/routes.hpp"
#include "pf/json/js_parse.hpp"

using namespace pf::conversations;
using lapilli::Json;

namespace {

const Json& fixture() {
	static const Json data = [] {
		std::ifstream in(std::string(PF_TEST_FIXTURES) + "/06-conversations.json", std::ios::binary);
		std::ostringstream text;
		text << in.rdbuf();
		return pf::json::js_parse_body(text.str()).value();
	}();
	return data;
}

std::string dump(const Json& value) { return lapilli::json::stringify(value); }

std::optional<std::string> text(const Json& value) {
	return value.is_string() ? std::optional(value.get<std::string>()) : std::nullopt;
}

template <class F>
	requires std::invocable<F&>
std::string thrown(F&& run) {
	try {
		run();
	} catch (const std::exception& e) {
		return e.what();
	}
	return "(nothing)";
}

}

TEST_CASE("会話の指示は Node 版と同じ文") {
	for (const Json& c : fixture().at("prompts")) {
		const Json& in = c.at("input");
		const Json& t = in.at("target");
		const Target target{ t.at("kind"), t.at("id"), t.at("name"), text(t.at("description")) };
		PromptInput input{ .model = in.at("model"), .target = target, .domain = {}, .history = {}, .user_message = in.at("userMessage") };
		const std::string status = in.at("anatomiaStatus");
		input.status = status == "linked" ? AnatomiaStatus::linked : status == "unlinked" ? AnatomiaStatus::unlinked
			: status == "unavailable" ? AnatomiaStatus::unavailable : AnatomiaStatus::unconfigured;
		if (const Json& d = in.at("anatomiaDomain"); d.is_object())
			input.domain = pf::anatomia::Domain{ d.at("name"), text(d.at("description")), lapilli::json::js_number_value(d.at("implementorCount")) };
		for (const Json& h : in.at("history")) input.history.push_back({ h.at("role") == "user", h.at("content") });
		CHECK_EQ(build_prompt(input), c.at("output").get<std::string>());
	}
}

TEST_CASE("返答の読み取り: JSON でなければ文章として扱う") {
	for (const Json& c : fixture().at("replies")) {
		const Reply reply = parse_reply(c.at("text").get<std::string>());
		CHECK_EQ(dump(Json{ { "content", reply.content }, { "proposals", reply.proposals } }), dump(c.at("reply")));
	}
}

TEST_CASE("node-postgres に渡る値") {
	for (const Json& c : fixture().at("pgValues")) CHECK_EQ(pg_value(c.at("value")).value_or("(null)"), text(c.at("text")).value_or("(null)"));
}

TEST_CASE("SF- の番号") {
	for (const Json& c : fixture().at("codes")) CHECK_EQ(next_spec_code(c.at("codes").get<std::vector<std::string>>()), c.at("next").get<std::string>());
}

TEST_CASE("ドメイン候補の検査") {
	for (const Json& c : fixture().at("proposals"))
		CHECK_EQ(dump(parse_candidates(fixture().at("material"), c.at("text").get<std::string>()).value_or(Json(nullptr))), dump(c.at("candidates")));
}

TEST_CASE("失敗の文言は String(error) と同じ") {
	CHECK_EQ(error_string(std::runtime_error("postgres: ERROR:  duplicate key value violates unique constraint \"x\"\nDETAIL:  Key (a)=(b) already exists.")),
		std::string("error: duplicate key value violates unique constraint \"x\""));
	CHECK(pf::db::is_unique_violation(pf::db::PgError("postgres: FEHLER:  doppelter Schluesselwert", "23505")));
	//DETAIL に出る利用者の値では判定しない
	CHECK(!pf::db::is_unique_violation(pf::db::PgError("postgres: ERROR:  check failed\nDETAIL:  Failing row contains (unique).", "23514")));
	CHECK_EQ(error_string(JsTypeError("label.slice")), std::string("TypeError: label.slice is not a function"));
	const Json number = 5;
	CHECK_EQ(thrown([&] { slice_head(&number, 1, "x"); }), std::string("TypeError: x is not a function"));
}

PF_TEST_MAIN()
