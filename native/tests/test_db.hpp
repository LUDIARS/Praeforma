// Domain: native-server
#pragma once
//DB を使うテスト。tests/db-tests.mjs が使い捨ての Postgres に migration を当て、接続先を PF_TEST_DATABASE_URL で渡す
//  ctest だけで動かしたときは渡されないので、DB_TEST_CASE は何もせずに終わる (db-tests.mjs は、動いた印を数えて確かめる)
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "check.hpp"
#include "pf/db/pg.hpp"

namespace pf_test {

inline std::string database_url() {
	const char* url = std::getenv("PF_TEST_DATABASE_URL");
	return url ? url : "";
}

inline void with_database(const char* name, void (*fn)(pf::db::Connection&)) {
	const std::string url = database_url();
	if (url.empty()) return;
	const auto db = pf::db::Connection::open(url);
	fn(*db);
	std::printf("ran  %s\n", name);
}

}

#define DB_TEST_CASE(name) \
	static void PF_CAT(pf_db_fn_, __LINE__)(pf::db::Connection& db); \
	static pf_test::Register PF_CAT(pf_db_reg_, __LINE__)(name, [] { pf_test::with_database(name, PF_CAT(pf_db_fn_, __LINE__)); }); \
	static void PF_CAT(pf_db_fn_, __LINE__)(pf::db::Connection& db)
