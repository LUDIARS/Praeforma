// Domain: native-server
#pragma once
//role と database を作るときの接続設定 (server/src/lib/db-init-config.ts)
#include <optional>
#include <stdexcept>
#include <string>

namespace pf::cli {

//what() に接続 URL も password も入れない
class DbInitConfigError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

struct DbInitConfig {
	std::string admin_url;
	std::string role;
	std::string password;
	std::string database;
};

DbInitConfig parse_db_init_config(const std::optional<std::string>& admin_url, const std::optional<std::string>& app_url);

}
