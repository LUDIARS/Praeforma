// Domain: reference-materials
//参照資料の本文の取得に使う読み方を、Node で作った期待値 (tests/fixtures/09-references.json) と比べる
#include <fstream>
#include <sstream>

#include "check.hpp"
#include "lapilli/json.hpp"
#include "pf/areas/a09_references/reference_content.hpp"
#include "pf/areas/a09_references/whatwg_url.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"

using namespace pf;
using lapilli::Json;

namespace {

const Json& fixture() {
	static const Json data = [] {
		std::ifstream in(std::string(PF_TEST_FIXTURES) + "/09-references.json", std::ios::binary);
		std::ostringstream text;
		text << in.rdbuf();
		return json::js_parse_body(text.str()).value();
	}();
	return data;
}

//入力を付けて比べる (落ちたときにどの入力か分かるように)
std::string labelled(const Json& input, const std::string& value) { return input.dump() + " -> " + value; }

}

TEST_CASE("references: new URL と同じに読む・拒む") {
	for (const Json& row : fixture().at("urls")) {
		const auto url = references::parse_whatwg_url(row.at(0).get<std::string>());
		Json actual(nullptr);
		if (url) actual = Json::array({ url->protocol, url->username, url->password, url->hostname, url->port, url->pathname, url->search, url->hash, url->origin });
		CHECK_EQ(labelled(row.at(0), actual.dump()), labelled(row.at(0), row.at(1).dump()));
	}
}

TEST_CASE("references: 深い blob: の URL でも止まらない") {
	std::string text;
	for (int i = 0; i < 200000; ++i) text += "blob:";
	const auto url = references::parse_whatwg_url(text + "https://a.test/");
	CHECK(url && url->origin == "null");
}

TEST_CASE("references: Confluence は設定した origin の文書だけに要求を作る") {
	for (const Json& row : fixture().at("confluenceRequests")) {
		Json actual = Json::object();
		try {
			actual["url"] = references::build_confluence_request(row.at(0).get<std::string>(), row.at(1).get<std::string>());
		} catch (const http::AppError& e) {
			actual["status"] = e.status();
			actual["error"] = e.error();
		}
		const Json input = Json::array({ row.at(0), row.at(1) });
		CHECK_EQ(labelled(input, lapilli::json::stringify(actual)), labelled(input, lapilli::json::stringify(row.at(2))));
	}
}

TEST_CASE("references: Confluence の本文を文字だけにする") {
	for (const Json& row : fixture().at("confluenceText"))
		CHECK_EQ(labelled(row.at(0), references::confluence_text(row.at(0).get<std::string>())), labelled(row.at(0), row.at(1).get<std::string>()));
}

PF_TEST_MAIN()
