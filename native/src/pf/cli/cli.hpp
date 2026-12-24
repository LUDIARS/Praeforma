// Domain: native-server
#pragma once
//praeforma-native の一回限りのコマンド (server/scripts/ の migrate.ts・db-init.ts・pf-snapshot.ts)
#include <string>
#include <vector>

#include "pf/config.hpp"

namespace pf::cli {

//引数を UTF-8 で読む (実体は platform_win.cpp と platform_posix.cpp。Windows の argv は既定の文字コードなので、日本語のパスが壊れる)。実行ファイル名は含めない
std::vector<std::string> utf8_args(int argc, char** argv);

//最初の引数でコマンドを選んで実行し、終了コードを返す。知らないコマンドは使い方を出して 2
int run(const std::vector<std::string>& args, const EnvLookup& env = process_env);

//PRAEFORMA_DATABASE_URL へ server/migrations/NNN_*.sql を番号順に当てる
int migrate(const std::vector<std::string>& args, const EnvLookup& env);
//PRAEFORMA_DB_ADMIN_URL で、Praeforma 用の role と database を作る (あれば何もしない)
int db_init(const std::vector<std::string>& args, const EnvLookup& env);
//設計データの写しを、作業しているブランチの .praeforma/ へ書き出す (spec/feature/branch-snapshot.md PF-SNAP-2)
int snapshot(const std::vector<std::string>& args, const EnvLookup& env);

}
