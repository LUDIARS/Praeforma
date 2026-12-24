// Domain: native-server
#pragma once
//起動時の環境変数 (server/src/config.ts と server/src/db/mode.ts のうち、native が今受け持つ分)
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace pf {

using EnvLookup = std::function<std::optional<std::string>(const std::string&)>;

//プロセスの環境変数を読む
std::optional<std::string> process_env(const std::string& name);

struct AppConfig {
	int port = 8889;
	std::string public_url;
	std::vector<std::string> additional_allowed_origins;
	bool local_mode = false;
	std::string local_storage = "sqlite";	//sqlite / postgres
	std::optional<std::string> database_url;	//PRAEFORMA_DATABASE_URL (Node 版と同じ変数)。ログに出さない
};

//値が壊れていれば std::invalid_argument。起動側は止める (黙って既定値で動かない)
AppConfig load_config(const EnvLookup& env = process_env);

//native が今の段で動かせる構成か。動かせなければ理由を返す
std::optional<std::string> unsupported_reason(const AppConfig& config);

}
