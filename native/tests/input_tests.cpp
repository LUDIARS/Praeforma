//書き込みの入口: Hono のクエリ (getQueryParam)・本文の JSON (JSON.parse)・zod の検査を、Node で作った期待値と突き合わせる
#include <fstream>
#include <sstream>

#include "pf/utf8_path.hpp"
#include "check.hpp"
#include "lapilli/json.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/routes/domain_schemas.hpp"
#include "pf/routes/spec_schemas.hpp"
#include "pf/zod/zod.hpp"

using lapilli::Json;

namespace {

Json fixtures() {
	std::ifstream in(pf::utf8_path(PF_TEST_FIXTURES "/text.json"), std::ios::binary);
	std::stringstream ss;
	ss << in.rdbuf();
	return lapilli::json::parse(ss.str());
}

std::string show(const std::optional<std::string>& v) { return v ? "\"" + *v + "\"" : "null"; }

}

TEST_CASE("hono_query: Hono の getQueryParam と同じ") {
	const Json f = fixtures();
	for (const Json& c : f.at("query")) {
		const auto got = pf::http::hono_query(c.at(0).get<std::string>(), c.at(1).get<std::string>());
		const std::optional<std::string> want = c.at(2).is_null() ? std::nullopt : std::optional<std::string>(c.at(2).get<std::string>());
		CHECK_EQ(show(got), show(want));
	}
}

TEST_CASE("js_parse_body: JSON.parse と同じ値") {
	const auto parse = [](std::string_view text) {
		const auto v = pf::json::js_parse_body(text);
		return v ? lapilli::json::stringify(*v) : std::string("<null>");
	};
	CHECK_EQ(parse("{\"a\":1,\"b\":2,\"a\":3}"), std::string("{\"a\":3,\"b\":2}"));
	CHECK_EQ(parse("\xEF\xBB\xBF {\"a\":[1.5,-0,1e21,12345678901234567890]} "), std::string("{\"a\":[1.5,0,1e+21,12345678901234567000]}"));
	CHECK_EQ(parse("[1e400,-1e400]"), std::string("[null,null]"));
	CHECK_EQ(parse("\"\\ud800x\\ud83d\\ude00\""), std::string("\"\xEF\xBF\xBDx\xF0\x9F\x98\x80\""));
	CHECK_EQ(parse("\"\xff\""), std::string("\"\xEF\xBF\xBD\""));
	CHECK_EQ(parse(""), std::string("<null>"));
	CHECK_EQ(parse("{\"a\":1,}"), std::string("<null>"));
	CHECK_EQ(parse("01"), std::string("<null>"));
	CHECK_EQ(parse("1."), std::string("<null>"));
	CHECK_EQ(parse("\"\t\""), std::string("<null>"));
	CHECK_EQ(parse("\v1"), std::string("<null>"));
	CHECK_EQ(parse("{\"__proto__\":{\"x\":1}}"), std::string("{\"__proto__\":{\"x\":1}}"));
	//配列の添字になるキーは数の昇順で先に (JSON.parse → JSON.stringify と同じ)
	CHECK_EQ(parse("{\"b\":1,\"2\":1,\"a\":1,\"10\":2,\"01\":3,\"4294967295\":4,\"4294967294\":5,\"-1\":6,\"1.5\":7,\"2\":8}"),
		std::string("{\"2\":8,\"10\":2,\"4294967294\":5,\"b\":1,\"a\":1,\"01\":3,\"4294967295\":4,\"-1\":6,\"1.5\":7}"));
}

TEST_CASE("zod: safeParse の出力と error.flatten() が zod と同じ") {
	using namespace pf::zod;
	const auto arrays = object({
		{ "exact", optional(array(number(), std::nullopt, std::nullopt, 4)) },
		{ "few", optional(array(string(), 2, 3)) },
		{ "n", optional(number()->min(-1.5)->max(10)) },
	});
	const auto position = union_({ array(number(), std::nullopt, std::nullopt, 3), array(number(), std::nullopt, std::nullopt, 4) });
	const auto unions = object({
		{ "p", optional(position) },
		{ "items", optional(array(object({
			{ "p", optional(position) },
			{ "k", optional(enum_({ "a", "b" })) },
			{ "n", optional(number()->int_()->min(0)) },
		}))) },
	});
	const auto spec_terms = object({
		{ "measurements", optional(pf::routes::spec_measurements_schema()) },
		{ "contracts", optional(pf::routes::spec_contracts_schema()) },
	});
	const Json f = fixtures();
	for (const Json& c : f.at("zod")) {
		const std::string name = c.at("schema").get<std::string>();
		const Schema& schema = name == "domainRegistration" ? static_cast<const Schema&>(*pf::routes::domain_registration_schema())
			: name == "domainUpdate" ? static_cast<const Schema&>(*pf::routes::domain_update_schema())
			: name == "unions" ? static_cast<const Schema&>(*unions)
			: name == "specTerms" ? static_cast<const Schema&>(*spec_terms)
			: static_cast<const Schema&>(*arrays);
		const Result r = safe_parse(schema, &c.at("input"));
		if (c.contains("data")) {
			CHECK(r.success());
			if (r.success()) CHECK_EQ(lapilli::json::stringify(*r.data), lapilli::json::stringify(c.at("data")));
		} else {
			CHECK(!r.success());
			CHECK_EQ(lapilli::json::stringify(r.flatten()), lapilli::json::stringify(c.at("flatten")));
		}
	}
}

PF_TEST_MAIN()
