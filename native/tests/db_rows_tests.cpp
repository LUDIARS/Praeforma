//Drizzle の行の出し方 (rows.cpp) を、Node 版で取った値と突き合わせる
#include "check.hpp"
#include "lapilli/sqlite.hpp"
#include "pf/db/rows.hpp"

using namespace pf::db;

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

TEST_CASE("read_row: 列の型ごとの出し方とキー順") {
	lapilli::sqlite::OpenOptions options;
	options.create = true;
	auto db = lapilli::sqlite::Database::open(":memory:", options);
	db.exec("CREATE TABLE layout_objects (id TEXT, layout_id TEXT, object_id TEXT, position TEXT, rotation TEXT, scale TEXT,"
			" parent_layout_object_id TEXT, lock_transform INTEGER, ordinal INTEGER, created_at INTEGER, updated_at INTEGER)");
	db.exec("INSERT INTO layout_objects VALUES ('lo1', 'l1', 'o1', '[0.1,1e21,-0]', '[0,0,0]', '[1, 1, 1]', NULL, 1, 9007199254740993,"
			" 1765690181605, NULL)");
	auto stmt = db.prepare(select_from(layout_objects()));
	const auto row = stmt.first([](const lapilli::sqlite::Statement& r) { return read_row(r, layout_objects()); });
	CHECK(row.has_value());
	CHECK_EQ(lapilli::json::stringify(*row), std::string(
		R"({"id":"lo1","layoutId":"l1","objectId":"o1","position":[0.1,1e+21,0],"rotation":[0,0,0],"scale":[1,1,1],)"
		R"("parentLayoutObjectId":null,"lockTransform":true,"ordinal":9007199254740992,"createdAt":"2025-12-14T05:29:41.605Z","updatedAt":null})"));
}

PF_TEST_MAIN()
