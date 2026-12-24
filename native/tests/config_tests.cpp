// Domain: native-server
#include <map>

#include "check.hpp"
#include "pf/config.hpp"

using namespace pf;

static EnvLookup env_of(std::map<std::string, std::string> values) {
	return [values](const std::string& name) -> std::optional<std::string> {
		const auto it = values.find(name);
		if (it == values.end()) return std::nullopt;
		return it->second;
	};
}

TEST_CASE("config: 既定値は config.ts と同じ") {
	const AppConfig c = load_config(env_of({}));
	CHECK_EQ(c.port, 8889);
	CHECK_EQ(c.public_url, std::string("http://localhost:8889"));
	CHECK(!c.local_mode);
	CHECK_EQ(c.local_storage, std::string("postgres"));
	CHECK(!c.database_url);
	CHECK(c.additional_allowed_origins.empty());
}

TEST_CASE("config: 個人用モードの既定は sqlite、publicUrl は PRAEFORMA_PORT の文字列を埋める") {
	const AppConfig c = load_config(env_of({ { "PRAEFORMA_LOCAL_MODE", "1" }, { "PRAEFORMA_PORT", "9001" } }));
	CHECK(c.local_mode);
	CHECK_EQ(c.port, 9001);
	CHECK_EQ(c.public_url, std::string("http://localhost:9001"));
	CHECK_EQ(c.local_storage, std::string("sqlite"));
	CHECK(load_config(env_of({ { "PRAEFORMA_LOCAL_MODE", "true" } })).local_mode);
	CHECK(!load_config(env_of({ { "PRAEFORMA_LOCAL_MODE", "yes" } })).local_mode);
}

TEST_CASE("config: 知らない保存先・壊れたポート・不正な追加 Origin は起動を止める") {
	CHECK_THROWS(load_config(env_of({ { "PRAEFORMA_LOCAL_MODE", "1" }, { "PRAEFORMA_LOCAL_STORAGE", "mysql" } })));
	CHECK_EQ(load_config(env_of({ { "PRAEFORMA_LOCAL_MODE", "1" }, { "PRAEFORMA_LOCAL_STORAGE", " Postgres " } })).local_storage, std::string("postgres"));
	CHECK_EQ(load_config(env_of({ { "PRAEFORMA_LOCAL_MODE", "1" }, { "PRAEFORMA_LOCAL_STORAGE", "SQLITE" } })).local_storage, std::string("sqlite"));
	for (const char* port : { "", "abc", "0", "65536", "80a", "123456" }) {
		CHECK_THROWS(load_config(env_of({ { "PRAEFORMA_PORT", port } })));
	}
	CHECK_THROWS(load_config(env_of({ { "PRAEFORMA_ALLOWED_ORIGINS", "http://evil.com" } })));
}

TEST_CASE("config: native の保存先は Postgres だけ。SQLite なら理由を返す") {
	CHECK(!unsupported_reason(load_config(env_of({}))));	//複数人モードは常に Postgres
	CHECK(unsupported_reason(load_config(env_of({ { "PRAEFORMA_LOCAL_MODE", "1" } }))).has_value());
	CHECK(unsupported_reason(load_config(env_of({ { "PRAEFORMA_LOCAL_MODE", "1" }, { "PRAEFORMA_LOCAL_STORAGE", "sqlite" } }))).has_value());
	const AppConfig pg = load_config(env_of({ { "PRAEFORMA_LOCAL_MODE", "1" }, { "PRAEFORMA_LOCAL_STORAGE", "postgres" },
		{ "PRAEFORMA_DATABASE_URL", "postgres://127.0.0.1:5432/pf" } }));
	CHECK(!unsupported_reason(pg));
	CHECK_EQ(pg.database_url.value_or(""), std::string("postgres://127.0.0.1:5432/pf"));
}

PF_TEST_MAIN()
