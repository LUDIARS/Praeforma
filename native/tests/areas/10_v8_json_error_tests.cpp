// Domain: acceptance-tracking
//JSON.parse の誤りの文言 (V8) を、Node で作った期待値と突き合わせる。
//期待値は native/tools/gen-10-v8-json-error.mjs で作り直す。PF_V8_JSON_CASES に別のファイルを渡すと、それも比べる
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "check.hpp"
#include "lapilli/json.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a10_acceptance_events/v8_json_error.hpp"

using lapilli::Json;

namespace {

//期待値のファイルには \u0000 や深い入れ子の文字列も入る。値としての入れ子は浅い
Json load(const std::string& path) {
	std::ifstream in(path, std::ios::binary);
	if (!in) throw std::runtime_error("cannot read " + path);
	std::stringstream text;
	text << in.rdbuf();
	return Json::parse(text.str());
}

void compare(const std::string& path) {
	const Json data = load(path);
	std::size_t bad = 0, failures = 0;
	for (const Json& c : data.at("cases")) {
		const std::string input = c.at(0).get<std::string>();
		const auto actual = pf::json::v8_json_error(input);
		const std::string expected = c.at(1).is_null() ? "(ok)" : c.at(1).get<std::string>();
		const std::string got = actual ? pf::json::utf16_to_json(*actual) : "(ok)";
		if (!c.at(1).is_null()) ++bad;
		if (got == expected) continue;
		if (++failures <= 20) std::fprintf(stderr, "input %s\n  node:   %s\n  native: %s\n", c.at(0).dump().substr(0, 300).c_str(), expected.c_str(), got.c_str());
	}
	std::printf("%zu cases, %zu errors\n", data.at("cases").size(), bad);
	CHECK_EQ(failures, std::size_t{0});
	CHECK(bad > 100);
}

}

TEST_CASE("the JSON.parse messages match Node") { compare(std::string(PF_TEST_FIXTURES) + "/10-v8-json-error.json"); }

TEST_CASE("more cases given by PF_V8_JSON_CASES") {
	if (const char* path = std::getenv("PF_V8_JSON_CASES")) compare(path);
}

TEST_CASE("a message cut inside a surrogate pair") {
	const auto message = pf::json::v8_json_error("😀");
	CHECK(message.has_value());
	CHECK_EQ(pf::json::utf16_to_json(*message), std::string("\"Unexpected token '\\ud83d', \\\"😀\\\" is not valid JSON\""));
	CHECK_EQ(pf::json::utf16_to_utf8(*message), std::string("Unexpected token '\xEF\xBF\xBD', \"😀\" is not valid JSON"));
	CHECK_EQ(pf::json::utf16_to_json(std::u16string(1, char16_t(0xDC00)) + u"\"\n"), std::string("\"\\udc00\\\"\\n\""));
	CHECK_EQ(pf::json::utf16_to_json(u""), std::string("\"\""));
}

TEST_CASE("broken UTF-8 is read as U+FFFD") {
	const auto message = pf::json::v8_json_error("[\xFF]");
	CHECK(message.has_value());
	CHECK_EQ(pf::json::utf16_to_utf8(*message), std::string("Unexpected token '\xEF\xBF\xBD', \"[\xEF\xBF\xBD]\" is not valid JSON"));
}

PF_TEST_MAIN()
