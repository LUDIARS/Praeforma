// Domain: native-server
#pragma once
//リポジトリ root (web/dist と server/package.json の基点) を決める
#include <filesystem>
#include <optional>

#include "pf/config.hpp"

namespace pf {

//PRAEFORMA_REPO_ROOT があればそれ。無ければ実行ファイルの場所、次に作業ディレクトリから上へ
//server/package.json と web/ を両方持つディレクトリを探す。見つからなければ空
std::optional<std::filesystem::path> resolve_repo_root(const EnvLookup& env = process_env);

//dir が root の目印 (server/package.json と web/) を持つか
bool looks_like_repo_root(const std::filesystem::path& dir);

}
