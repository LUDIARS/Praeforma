#include "pf/config.hpp"

#include <cstdlib>
#include <stdexcept>

#ifdef _WIN32
#include "lapilli/process.hpp"
#endif
#include "lapilli/text.hpp"
#include "pf/local_access.hpp"

namespace pf {

std::optional<std::string> process_env(const std::string& name) {
#ifdef _WIN32
	// Lapilli reads GetEnvironmentStringsW and converts to UTF-8. getenv uses the active code page.
	return lapilli::process::env_get(lapilli::process::current_environment(), name);
#else
	const char* value = std::getenv(name.c_str());
	if (!value) return std::nullopt;
	return std::string(value);
#endif
}

namespace {

//Number(PRAEFORMA_PORT)。native では 1..65535 の整数だけを受ける (Node 版は NaN のまま起動して listen で落ちる)
int parse_port(const std::string& text) {
	if (text.empty() || text.size() > 5) throw std::invalid_argument("PRAEFORMA_PORT must be an integer between 1 and 65535");
	int value = 0;
	for (char c : text) {
		if (c < '0' || c > '9') throw std::invalid_argument("PRAEFORMA_PORT must be an integer between 1 and 65535");
		value = value * 10 + (c - '0');
	}
	if (value < 1 || value > 65535) throw std::invalid_argument("PRAEFORMA_PORT must be an integer between 1 and 65535");
	return value;
}

}

AppConfig load_config(const EnvLookup& env) {
	AppConfig config;
	const auto port_text = env("PRAEFORMA_PORT");
	config.port = port_text ? parse_port(*port_text) : 8889;
	//Node 版と同じく、未設定なら PRAEFORMA_PORT の文字列をそのまま埋める
	config.public_url = env("PRAEFORMA_PUBLIC_URL").value_or("http://localhost:" + port_text.value_or("8889"));
	config.additional_allowed_origins = parse_additional_origins(env("PRAEFORMA_ALLOWED_ORIGINS"));
	const auto local = env("PRAEFORMA_LOCAL_MODE");
	config.local_mode = local && (*local == "1" || *local == "true");
	if (config.local_mode) {
		//mode.ts の parseLocalStorage: 前後の空白を除き、大小を無視する
		const auto storage = env("PRAEFORMA_LOCAL_STORAGE");
		const std::string v = storage ? lapilli::text::ascii_lower(lapilli::text::js_trim(*storage)) : "";
		if (v.empty() || v == "sqlite") config.local_storage = "sqlite";
		else if (v == "postgres") config.local_storage = "postgres";
		//知らない値は起動を止める (黙って別の DB を使わない)。値は mode.ts と同じく出す
		else throw std::invalid_argument("PRAEFORMA_LOCAL_STORAGE must be \"sqlite\" or \"postgres\" (got \"" + *storage + "\")");
	} else {
		config.local_storage = "postgres";
	}
	config.database_url = env("PRAEFORMA_DATABASE_URL");
	return config;
}

std::optional<std::string> unsupported_reason(const AppConfig& config) {
	if (!config.local_mode) return "praeforma-native supports only the personal mode yet (set PRAEFORMA_LOCAL_MODE=1); use the Node server for the multi-user mode";
	//C++ 版は Postgres だけを持つ (spec/plan/native-migration.md D2)。SQLite の個人用データは Node 版で Postgres へ写してから使う
	if (config.local_storage != "postgres") return "praeforma-native supports only PRAEFORMA_LOCAL_STORAGE=postgres (SQLite is not ported; copy the data with `npm run migrate:sqlite-to-postgres -w server`)";
	return std::nullopt;
}

}
