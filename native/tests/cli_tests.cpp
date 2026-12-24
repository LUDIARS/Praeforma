// Domain: native-server
//一回限りのコマンドのうち、DB も通信も使わない部分。期待値は Node 版のテスト (sql-statements・db-init-config・branch-snapshot) と同じ
#include <concepts>
#include <filesystem>
#include <optional>
#include <string>

#include "check.hpp"
#include "lapilli/fs.hpp"
#include "pf/cli/cli.hpp"
#include "pf/cli/db_init.hpp"
#include "pf/cli/migrate.hpp"
#include "pf/cli/snapshot.hpp"

using namespace pf::cli;
namespace stdfs = std::filesystem;

namespace {

std::string sql_file(const char* name) {
	const stdfs::path fixtures = lapilli::fs::from_utf8(PF_TEST_FIXTURES);
	return lapilli::fs::read_file_or_throw(fixtures.parent_path().parent_path().parent_path() / "server" / "migrations" / name, 1 << 20);
}

template <class F>
	requires std::invocable<F&>
std::string error_of(F&& fn) {
	try {
		fn();
		return "";
	} catch (const std::exception& e) {
		return e.what();
	}
}

constexpr const char* kAdmin = "postgres://admin:secret@localhost:5432/postgres";

}

TEST_CASE("migrate: 先頭のコメント行だけを剥がす") {
	CHECK_EQ(strip_leading_comments("-- 見出し\nALTER TABLE t ADD COLUMN c text"), std::string("ALTER TABLE t ADD COLUMN c text"));
	CHECK_EQ(strip_leading_comments("\n-- a\n-- b\n\nSELECT 1"), std::string("SELECT 1"));
	CHECK_EQ(strip_leading_comments("-- コメントだけ\n--\n"), std::string());
	CHECK_EQ(strip_leading_comments("CREATE TABLE t (\n  -- 説明\n  id text\n)"), std::string("CREATE TABLE t (\n  -- 説明\n  id text\n)"));
}

TEST_CASE("migrate: 見出しコメントの直後の文も拾う") {
	const auto all = split_sql_statements("-- ヘッダ\n-- 続き\n\n-- (1)\nALTER TABLE domains ADD COLUMN a text;\nALTER TABLE projects ADD COLUMN b text;\n\n-- (2)\nCREATE TABLE t (\n  id text\n);");
	CHECK_EQ(all.size(), std::size_t{ 3 });
	CHECK(all.size() == 3 && all[0].starts_with("ALTER TABLE domains") && all[2].starts_with("CREATE TABLE t"));
}

TEST_CASE("migrate: ドル引用・文字列・コメントの中の ; では割らない") {
	const auto all = split_sql_statements(
		"CREATE OR REPLACE FUNCTION f() RETURNS trigger LANGUAGE plpgsql AS $$\nDECLARE h text;\nBEGIN\n  h := 'a;';\n  RETURN NEW;\nEND $$;\n"
		"DO $body$ BEGIN\n  PERFORM 1;\nEND $body$;\n"
		"INSERT INTO t VALUES ('x;', 'it''s;');\r\n"
		"-- コメント;\n/* ブロック;\n   コメント; */ SELECT 2;\n"
		"SELECT \"a;b\" FROM t;\u3000\n"
		"SELECT $1; SELECT 3;");
	CHECK_EQ(all.size(), std::size_t{ 6 });
	if (all.size() != 6) return;
	CHECK(all[0].starts_with("CREATE OR REPLACE FUNCTION f()") && all[0].ends_with("END $$"));
	CHECK(all[1].starts_with("DO $body$ BEGIN") && all[1].ends_with("END $body$"));
	CHECK_EQ(all[2], std::string("INSERT INTO t VALUES ('x;', 'it''s;')"));
	CHECK(all[3].starts_with("/* ブロック;") && all[3].ends_with("SELECT 2"));
	CHECK_EQ(all[4], std::string("SELECT \"a;b\" FROM t"));
	CHECK_EQ(all[5], std::string("SELECT $1; SELECT 3"));
}

TEST_CASE("migrate: 閉じない引用やコメントでも止まらず、残りを 1 文にする") {
	for (const char* sql : { "SELECT 'a;\n", "SELECT 1 /* a;\n", "SELECT $$a;\n", "SELECT $x", "$" }) CHECK_EQ(split_sql_statements(sql).size(), std::size_t{ 1 });
	CHECK(split_sql_statements("").empty());
	CHECK(split_sql_statements(";\n;\n-- a").empty());
}

TEST_CASE("migrate: 004 の表と 014 の関数が欠けない") {
	const auto screen_flow = split_sql_statements(sql_file("004_screen_flow.sql"));
	for (const char* table : { "transitions", "spec_conversations", "spec_messages", "cc_links" }) {
		bool found = false;
		for (const auto& s : screen_flow) found = found || s.starts_with(std::string("CREATE TABLE IF NOT EXISTS ") + table);
		CHECK(found);
	}
	bool function = false;
	for (const auto& s : split_sql_statements(sql_file("014_spec_versioning.sql"))) {
		if (s.starts_with("CREATE OR REPLACE FUNCTION record_spec_addition()")) function = s.ends_with("END $$");
		CHECK(!s.starts_with("DECLARE") && !s.starts_with("BEGIN") && !s.starts_with("END"));
	}
	CHECK(function);
}

TEST_CASE("db-init: 接続先の URL から role・password・database を読む") {
	const auto config = parse_db_init_config(kAdmin, "postgresql://praeforma:p%40ss%27word@localhost:5432/praeforma");
	CHECK_EQ(config.admin_url, std::string(kAdmin));
	CHECK_EQ(config.role, std::string("praeforma"));
	CHECK_EQ(config.password, std::string("p@ss'word"));
	CHECK_EQ(config.database, std::string("praeforma"));
	CHECK_EQ(parse_db_init_config(kAdmin, std::nullopt).password, std::string("praeforma"));
}

TEST_CASE("db-init: 足りない・形の違う設定は断り、URL も password も出さない") {
	const auto error = [](std::optional<std::string> admin, std::optional<std::string> app) {
		return error_of([&] { parse_db_init_config(admin, app); });
	};
	CHECK(error(std::nullopt, std::nullopt).find("未設定") != std::string::npos);
	CHECK(error("", std::nullopt).find("未設定") != std::string::npos);
	CHECK(error("https://admin.invalid/postgres", std::nullopt).find("scheme") != std::string::npos);
	CHECK(error(kAdmin, "https://a:b@h/c").find("scheme") != std::string::npos);
	CHECK(error(kAdmin, "postgres://bad-role:pw@localhost:5432/praeforma").find("role/database 名") != std::string::npos);
	CHECK(error(kAdmin, "postgres://praeforma:pw@localhost:5432/db%2Fname").find("role/database 名") != std::string::npos);
	CHECK(error(kAdmin, "postgres://praeforma:pw@localhost:5432/").find("role/database 名") != std::string::npos);
	CHECK(error(kAdmin, "postgres://praeforma:%00@localhost:5432/praeforma").find("password は空または NUL") != std::string::npos);
	CHECK(error(kAdmin, "postgres://praeforma:%ff@localhost:5432/praeforma").find("percent encoding") != std::string::npos);
	const std::string hidden = error(kAdmin, "not a url containing do-not-log-this");
	CHECK(!hidden.empty() && hidden.find("do-not-log-this") == std::string::npos);
}

TEST_CASE("snapshot: project と http(s) の URL が必須で、URL は origin に揃える") {
	const auto options = parse_snapshot_args({ "--project", "P1", "--url", "http://127.0.0.1:8889/x", "--dir", "." });
	CHECK_EQ(options.project, std::string("P1"));
	CHECK_EQ(options.url, std::string("http://127.0.0.1:8889"));
	CHECK(options.dir.is_absolute());
	const auto fails = [](const std::vector<std::string>& args) { return !error_of([&] { parse_snapshot_args(args); }).empty(); };
	CHECK(fails({ "--project", "P1" }));
	CHECK(fails({ "--project", "../x", "--url", "http://127.0.0.1:1" }));
	CHECK(fails({ "--project", "P1", "--url", "file:///etc/passwd" }));
	CHECK(fails({ "--project", "P1", "--url", "http://h?x=1" }));
	CHECK(fails({ "--project", "--url", "http://h" }));
	CHECK(fails({ "P1" }));
}

TEST_CASE("snapshot: 写しの中を指す相対パスだけを受ける") {
	CHECK(is_snapshot_path(".praeforma/spec.md"));
	CHECK(is_snapshot_path(".praeforma/sub/a.json"));
	for (const char* bad : { "spec.md", ".praeforma/", ".praeforma/../a", ".praeforma/./a", ".praeforma\\a", "C:/.praeforma/a", ".praeforma//a", ".praeforma/a:b" }) CHECK(!is_snapshot_path(bad));
	CHECK(!is_snapshot_path(std::string_view(".praeforma/a\0b", 14)));
}

TEST_CASE("snapshot: 前回作って今回作らないものだけを消す") {
	const std::vector<pf::branch_snapshot::SnapshotFile> current = { { ".praeforma/manifest.json", "{}" }, { ".praeforma/model.json", "{}" } };
	const std::string previous = R"({"format":1,"project":"Demo","specVersion":"0.1.0","files":[".praeforma/model.json",".praeforma/old.md","../escape.txt",".praeforma/../x",".praeforma/manifest.json"]})";
	const auto plan = plan_snapshot_write(current, &previous);
	CHECK_EQ(plan.write.size(), std::size_t{ 2 });
	CHECK(plan.remove == std::vector<std::string>{ ".praeforma/old.md" });
	CHECK(plan_snapshot_write(current, nullptr).remove.empty());
	CHECK(!error_of([] { plan_snapshot_write({ { "src/index.ts", "" } }, nullptr); }).empty());
}

TEST_CASE("知らないコマンドは使い方を出して 2 で終わる") {
	CHECK_EQ(run({ "serve" }), 2);
}

PF_TEST_MAIN()
