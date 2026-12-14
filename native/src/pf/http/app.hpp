#pragma once
//個人用モードの HTTP の組み立て (index.ts の app と同じ順: middleware → /api/health → 静的配信)
#include <filesystem>
#include <optional>
#include <string>

#include "pf/config.hpp"
#include "pf/db/local_sqlite.hpp"
#include "portus/http.hpp"

namespace pf::http {

struct AppContext {
	AppConfig config;
	DbState db;
	std::string version;
	std::optional<std::filesystem::path> repo_root;
};

//GET /api/health の本文 (AIFormat RULE_SRE.md §2: ok / service / version)
portus::Json health_body(const AppContext& app);

//ルートとミドルウェアを入れた HttpServerOptions。並列数は呼び出し側が決める
//  ルートのハンドラは app を参照で持つので、app はサーバより長く生かす
portus::HttpServerOptions make_server_options(const AppContext& app, const portus::Logger& log = portus::Logger());

}
