// Domain: studio
//Studio の純粋な部分 (グラフの選び方、claude への指示文、出力の整え方) を Node 版で作った期待値と突き合わせる
//  期待値は native/tools/gen-05-studio-fixtures.mjs が作る tests/fixtures/05-studio.json
#include <concepts>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>

#include <unicode/uchar.h>

#include "check.hpp"
#include "lapilli/json.hpp"
#include "pf/areas/a05_studio/graph.hpp"
#include "pf/areas/a05_studio/suggest.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/routes/generation.hpp"

using lapilli::Json;
using namespace pf;

namespace {

const Json& fixtures() {
	static const Json all = [] {
		std::ifstream in(PF_TEST_FIXTURES "/05-studio.json", std::ios::binary);
		std::stringstream ss;
		ss << in.rdbuf();
		return json::js_parse_body(ss.str()).value();	//深い入れ子の期待値があるので、深さの上限が広い読み方を使う
	}();
	return all;
}

std::string dump(const Json& v) { return lapilli::json::stringify(v); }
void check_same(const Json& c, const std::string& what, const std::string& got, const std::string& want) {
	const std::string label = c.at("label").get<std::string>() + " " + what + ": ";
	CHECK_EQ(label + got, label + want);
}

//結果か、応答になるエラー ({ error, status })
template <class F>
	requires std::invocable<F&>
Json outcome(F&& run) {
	try {
		return run();
	} catch (const http::AppError& e) {
		Json out = e.to_json();
		out["status"] = e.status();
		return out;
	} catch (const std::runtime_error&) {
		return Json{ { "error", "internal_error" }, { "status", 500 } };
	}
}

}

TEST_CASE("語の文字の種類は Node の /[\\p{L}\\p{N}_]/u と同じ (片方の版にしか無い文字を除く)") {
	std::vector<bool> node(0x110000);
	for (const Json& range : fixtures().at("words"))
		for (int cp = range[0].get<int>(); cp <= range[1].get<int>(); ++cp) node[static_cast<std::size_t>(cp)] = true;
	const double node_unicode = std::strtod(fixtures().at("unicode").get<std::string>().c_str(), nullptr);
	int wrong = 0, only_one_side = 0;
	for (int cp = 0; cp < 0x110000; ++cp) {
		if (cp >= 0xD800 && cp <= 0xDFFF) continue;
		//1 文字では 2 単位に足りないので、前に "aa" を付けて長さで見る
		std::string text = "aa";
		text += cp < 0x80 ? std::string(1, static_cast<char>(cp)) : [&] {
			std::string out;
			if (cp < 0x800) out = { static_cast<char>(0xC0 | (cp >> 6)) };
			else if (cp < 0x10000) out = { static_cast<char>(0xE0 | (cp >> 12)), static_cast<char>(0x80 | ((cp >> 6) & 63)) };
			else out = { static_cast<char>(0xF0 | (cp >> 18)), static_cast<char>(0x80 | ((cp >> 12) & 63)), static_cast<char>(0x80 | ((cp >> 6) & 63)) };
			out += static_cast<char>(0x80 | (cp & 63));
			return out;
		}();
		const auto tokens = studio::query_tokens(text);
		//小文字にすると 2 文字に分かれるもの (İ) も、先頭の文字で見れば足りる
		const bool word = tokens.size() == 1 && tokens[0].size() > 2;
		if (word == node[static_cast<std::size_t>(cp)]) continue;
		UVersionInfo age;
		u_charAge(cp, age);
		if (age[0] == 0 || age[0] + age[1] / 10.0 > node_unicode) ++only_one_side;
		else if (++wrong <= 5) std::fprintf(stderr, "U+%04X: native %d\n", static_cast<unsigned>(cp), word);
	}
	CHECK_EQ(wrong, 0);
	std::printf("     ICU %s / Node の Unicode %.1f: 片方の版にしか無い文字 %d\n", U_ICU_VERSION, node_unicode, only_one_side);
}

TEST_CASE("グラフの読み取りと選び方が Node と同じ") {
	for (const Json& c : fixtures().at("graphs")) {
		const Json got = outcome([&] {
			const auto graph = studio::parse_graph(json::js_parse_body(c.at("graph").get<std::string>()));
			studio::Implementors implementors;
			if (!c.at("view").is_null()) implementors = studio::parse_implementors(json::js_parse_body(c.at("view").get<std::string>()));
			return studio::select_graph(graph, implementors, { c.at("kind").get<std::string>(), c.at("name").get<std::string>() }, c.at("query").get<std::string>());
		});
		if (c.contains("error")) {
			check_same(c, "error", dump(got), dump(c.at("error")));
			continue;
		}
		check_same(c, "summary", got.value("summary", dump(got)), c.at("summary").get<std::string>());
		if (c.contains("result")) check_same(c, "result", dump(got), dump(c.at("result")));
		//根拠の版 (sourceRevision) に使うハッシュ
		check_same(c, "sha256", routes::generation::digest(dump(got)), c.at("sha256").get<std::string>());
	}
}

TEST_CASE("claude への指示文が Node と同じ") {
	for (const Json& c : fixtures().at("prompts").at("suggest")) {
		const Json& in = c.at("input");
		const auto text = [&](const char* key) { return in.value(key, std::string()); };
		check_same(c, "prompt", studio::suggest_prompt({ text("projectName"), text("targetKind"), text("targetName"), text("targetDescription"),
			in.at("existingTitles").get<std::vector<std::string>>(), text("note") }), c.at("prompt").get<std::string>());
	}
	for (const Json& c : fixtures().at("prompts").at("ingest"))
		check_same(c, "prompt", studio::ingest_prompt(c.at("projectName").get<std::string>(), c.at("material").get<std::string>(), c.at("kind").get<std::string>()),
			c.at("prompt").get<std::string>());
}

TEST_CASE("claude の出力の取り出し方と整え方が Node と同じ") {
	for (const Json& c : fixtures().at("normalized")) {
		const std::string output = c.at("output").get<std::string>();
		check_same(c, "suggest", dump(outcome([&] { return studio::suggested_requirements(routes::generation::extract(output)); })), dump(c.at("suggest")));
		check_same(c, "ingest", dump(outcome([&] { return studio::ingest_proposal(routes::generation::extract(output)); })), dump(c.at("ingest")));
	}
}

PF_TEST_MAIN()
