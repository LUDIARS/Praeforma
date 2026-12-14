#pragma once
//個人用モードの HTTP の組み立て (index.ts の app と同じ順: middleware → /api/health → 静的配信)
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "pf/config.hpp"
#include "pf/db/pg.hpp"
#include "pf/git/activity.hpp"
#include "portus/http.hpp"

namespace pf::http {

//起動時に確かめた DB の状態 (Node 版の getDbState)。起動後は変えない
struct DbState {
	bool ok = false;
	std::optional<std::string> error;	//ok でないときの理由。秘密値・接続文字列は入れない
};

struct AppContext {
	AppConfig config;
	DbState db;
	std::shared_ptr<db::Pool> pool;	//db.ok のときだけある
	std::string version;
	std::optional<std::filesystem::path> repo_root;
	//一覧を git の更新順に並べるため (個人用モードでは常にある。無ければリポジトリ無しと同じ)
	std::shared_ptr<git::ProjectGitActivity> git_activity;
};

//GET /api/health の本文 (AIFormat RULE_SRE.md §2: ok / service / version)
portus::Json health_body(const AppContext& app);

//ルートとミドルウェアを入れた HttpServerOptions。並列数は呼び出し側が決める
//  ルートのハンドラは app を参照で持つので、app はサーバより長く生かす
portus::HttpServerOptions make_server_options(const AppContext& app, const portus::Logger& log = portus::Logger());

}
