// Domain: native-server
//JS の toLowerCase と shared/spec-terms.ts の移植を、Node で作った期待値 (tests/fixtures/text.json) と突き合わせる。
//期待値は native/tools/gen-text-fixtures.mjs で作り直す
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

#include "check.hpp"
#include "lapilli/json.hpp"
#include "pf/numeric.hpp"
#include "pf/text/code_points.hpp"
#include "pf/text/collate.hpp"
#include "pf/text/js_lower.hpp"
#include "pf/text/js_nfkc.hpp"
#include "pf/text/spec_terms.hpp"

using lapilli::Json;

namespace {

Json fixtures(const char* path = PF_TEST_FIXTURES "/text.json") {
	std::ifstream in(path, std::ios::binary);
	std::stringstream ss;
	ss << in.rdbuf();
	return lapilli::json::parse(ss.str());
}

void append_utf8(std::string& out, char32_t cp) {
	if (cp < 0x80) {
		out.push_back(static_cast<char>(cp));
	} else if (cp < 0x800) {
		out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else if (cp < 0x10000) {
		out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else {
		out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	}
}

std::string fnv1a64(const std::string& text) {
	std::uint64_t h = 0xcbf29ce484222325ULL;
	for (unsigned char c : text) h = (h ^ c) * 0x100000001b3ULL;
	char buf[17];
	std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
	return buf;
}

}

//期待値は native/tools/gen-collate-fixtures.mjs で作り直す
TEST_CASE("js_locale_compare: Node の localeCompare (既定と ja) と同じ") {
	using namespace pf::text;
	const Json cases = fixtures(PF_TEST_FIXTURES "/collate.json");
	CHECK(!cases.empty());
	for (const Json& row : cases) {
		const auto a = row.at(0).get<std::string>();
		const auto b = row.at(1).get<std::string>();
		CHECK_EQ(js_locale_compare(a, b, Locale::en_US), row.at(2).get<int>());
		CHECK_EQ(js_locale_compare(a, b, Locale::ja), row.at(3).get<int>());
	}
}

TEST_CASE("to_code_points / append_utf16: 対のサロゲートだけを 1 つにまとめ、書き戻すと元に戻る") {
	const std::u16string units = { u'a', u'\xD83D', u'\xDE00', u'\xD83D', u'\xDC00', u'\xD83D', u'\xD83D' };
	const std::u32string points = pf::text::to_code_points(units);
	CHECK(points == std::u32string({ U'a', 0x1F600, 0x1F400, 0xD83D, 0xD83D }));
	CHECK(pf::text::to_code_points(u"").empty());
	CHECK(pf::text::to_code_points(std::u16string{ u'\xDC00', u'\xD800' }) == std::u32string({ 0xDC00, 0xD800 }));
	std::u16string back;
	for (const char32_t point : points) pf::text::append_utf16(back, point);
	CHECK(back == units);
}

TEST_CASE("js_to_lower: 全コードポイント (Σ を除く) を並べた文字列が Node と同じ") {
	std::string all;
	for (char32_t cp = 0; cp <= 0x10FFFF; ++cp) {
		if ((cp >= 0xD800 && cp <= 0xDFFF) || cp == 0x03A3) continue;
		append_utf8(all, cp);
	}
	CHECK_EQ(fnv1a64(pf::text::js_to_lower(all)), fixtures().at("allLower").at("fnv1a64").get<std::string>());
}

TEST_CASE("js_to_lower: Σ の文脈と複数文字への写像") {
	const Json f = fixtures();
	for (const Json& c : f.at("lower"))
		CHECK_EQ(pf::text::js_to_lower(c.at(0).get<std::string>()), c.at(1).get<std::string>());
}

TEST_CASE("js_nfkc: 全コードポイント (Σ を除く) を並べた文字列が Node と同じ") {
	std::string all;
	for (char32_t cp = 0; cp <= 0x10FFFF; ++cp) {
		if ((cp >= 0xD800 && cp <= 0xDFFF) || cp == 0x03A3) continue;
		append_utf8(all, cp);
	}
	CHECK_EQ(fnv1a64(pf::text::js_nfkc(all)), fixtures().at("allNfkc").at("fnv1a64").get<std::string>());
}

TEST_CASE("js_nfkc: 結合文字・ハングル・半角カナを混ぜた乱数列が Node と同じ") {
	const Json f = fixtures().at("nfkcMixed");
	std::vector<char32_t> pool;
	for (const Json& r : f.at("pool"))
		for (auto cp = r.at(0).get<std::uint32_t>(); cp <= r.at(1).get<std::uint32_t>(); ++cp) pool.push_back(cp);
	//gen-text-fixtures.mjs と同じ線形合同法
	std::uint32_t seed = f.at("seed").get<std::uint32_t>();
	const auto next_below = [&](std::uint32_t n) {
		seed = seed * 1103515245u + 12345u;
		return seed % n;
	};
	std::string input, output;
	const int count = f.at("count").get<int>();
	for (int i = 0; i < count; ++i) {
		std::string item;
		const std::uint32_t len = 1 + next_below(6);
		for (std::uint32_t k = 0; k < len; ++k) append_utf8(item, pool[next_below(pf::checked_narrow<std::uint32_t>(pool.size()))]);
		if (i > 0) {
			input += '\n';
			output += '\n';
		}
		input += item;
		output += pf::text::js_nfkc(item);
	}
	CHECK_EQ(fnv1a64(input), f.at("input").get<std::string>());
	CHECK_EQ(fnv1a64(output), f.at("fnv1a64").get<std::string>());
}

TEST_CASE("js_nfkc: 個別の例") {
	const Json f = fixtures();
	for (const Json& c : f.at("nfkc"))
		CHECK_EQ(pf::text::js_nfkc(c.at(0).get<std::string>()), c.at(1).get<std::string>());
}

TEST_CASE("spec_term_issues: specTermIssues(parseSpecTerms(...)) と同じ") {
	const Json f = fixtures();
	for (const Json& c : f.at("specTerms")) {
		const bool throws = c.contains("throws");
		bool threw = false;
		std::string got;
		try {
			got = lapilli::json::stringify(pf::text::spec_term_issues(c.at("measurements"), c.at("contracts")));
		} catch (const std::exception&) {
			threw = true;
		}
		CHECK_EQ(threw, throws);
		if (!throws) CHECK_EQ(got, lapilli::json::stringify(c.at("issues")));
	}
}

PF_TEST_MAIN()
