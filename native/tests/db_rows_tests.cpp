// Domain: native-server
//Drizzle (node-postgres) の行の出し方 (rows.cpp) を、Node 版で取った値と突き合わせる
#include <cmath>
#include <fstream>
#include <sstream>

#include "check.hpp"
#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/db/rows.hpp"

using namespace pf::db;
using lapilli::Json;

TEST_CASE("iso_from_ms: JSON.stringify(new Date(ms)) と同じ") {
	const std::pair<std::int64_t, const char*> cases[] = {
		{ 0, "1970-01-01T00:00:00.000Z" },
		{ 1765690181605, "2025-12-14T05:29:41.605Z" },
		{ -1, "1969-12-31T23:59:59.999Z" },
		{ -62198755200000, "-000001-01-01T00:00:00.000Z" },
		{ 253402300800000, "+010000-01-01T00:00:00.000Z" },
		{ 8640000000000000, "+275760-09-13T00:00:00.000Z" },
		{ -8640000000000000, "-271821-04-20T00:00:00.000Z" },
		{ 951782400000, "2000-02-29T00:00:00.000Z" },
	};
	for (const auto& [ms, expected] : cases) CHECK_EQ(iso_from_ms(ms), std::string(expected));
	CHECK_EQ(iso_from_ms(8640000000000001), std::string());	//Invalid Date → JSON では null
}

TEST_CASE("timestamptz: Postgres のテキスト出力に new Date() を当てた結果と同じ (tests/fixtures/text.json)") {
	std::ifstream in(PF_TEST_FIXTURES "/text.json", std::ios::binary);
	std::stringstream ss;
	ss << in.rdbuf();
	const Json f = lapilli::json::parse(ss.str());
	for (const Json& c : f.at("pgTimestamps")) {
		const auto ms = v8_date_from_pg_timestamptz(c.at(0).get<std::string>());
		const std::string iso = ms ? iso_from_ms(static_cast<std::int64_t>(*ms)) : "";
		const std::string got = iso.empty() ? "null" : "\"" + iso + "\"";
		CHECK_EQ(got, c.at(1).get<std::string>());
	}
}

TEST_CASE("read_row: 列の型ごとの出し方とキー順 (Postgres のテキスト出力から)") {
	const auto row = read_row({ "lo1", "l1", "o1", "[0.1, 1e21, -0]", "[0, 0, 0]", "\"[1, 1, 1]\"", std::nullopt, "t", "2147483647",
		"2025-12-14 05:29:41.605123+00", std::nullopt }, layout_objects());
	CHECK_EQ(lapilli::json::stringify(row), std::string(
		R"({"id":"lo1","layoutId":"l1","objectId":"o1","position":[0.1,1e+21,0],"rotation":[0,0,0],"scale":[1,1,1],)"
		R"("parentLayoutObjectId":null,"lockTransform":true,"ordinal":2147483647,"createdAt":"2025-12-14T05:29:41.605Z","updatedAt":null})"));
	//bigserial (mode number) は Number(text)、jsonb の文字列で JSON でないものはそのまま
	const auto attr = read_row({ "9007199254740993", "o1", "k", "\"plain\"", std::nullopt, "2026-01-01 00:00:00+09" }, object_attrs());
	CHECK_EQ(lapilli::json::stringify(attr), std::string(
		R"({"id":9007199254740992,"objectId":"o1","key":"k","value":"plain","inheritedFrom":null,"updatedAt":"2025-12-31T15:00:00.000Z"})"));
	//real は parseFloat
	const auto cam = read_row({ "c", "l", "main", "perspective", "[0,5,-10]", "[0,0,0]", "[0,1,0]", "60", "0.1", "NaN", "1000", "f" }, cameras());
	CHECK_EQ(lapilli::json::stringify(cam), std::string(
		R"({"id":"c","layoutId":"l","name":"main","kind":"perspective","position":[0,5,-10],"target":[0,0,0],"up":[0,1,0],)"
		R"("fov":60,"orthoSize":0.1,"near":null,"far":1000,"isDefault":false})"));
	CHECK_THROWS(read_row({ "lo1", "l1", "o1", "{broken", "[]", "[]", std::nullopt, "f", "0", std::nullopt, std::nullopt }, layout_objects()));
}

TEST_CASE("to_number・to_int64: 全体が数でなければ失敗にする") {
	CHECK(pf::to_number("1.50") == 1.5 && pf::to_number("-3") == -3 && pf::to_number("1e+20") == 1e20);
	CHECK(std::isnan(pf::to_number("NaN")) && std::isinf(pf::to_number("Infinity")));
	CHECK(pf::to_int64("9007199254740993") == 9007199254740993);
	for (const char* text : { "", " 1", "1x", "+1" }) CHECK_THROWS(pf::to_number(text));
	CHECK_THROWS(pf::to_int64("1.5"));
	CHECK_THROWS(pf::checked_narrow<std::int32_t>(std::int64_t{ 1 } << 31));
}

TEST_CASE("number_placeholders: ? を $n に (引用の中は変えない)") {
	CHECK_EQ(number_placeholders(R"(SELECT "a?" FROM t WHERE x = ? AND y = '?' AND z = ? LIMIT ?)"),
		std::string(R"(SELECT "a?" FROM t WHERE x = $1 AND y = '?' AND z = $2 LIMIT $3)"));
}

PF_TEST_MAIN()
