#pragma once
//ビルド済み web/dist の同一オリジン配信と SPA フォールバック (index.ts の app.get('/*') と同じ挙動)
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "portus/http.hpp"

namespace pf::http {

//1 ファイルの上限。web/dist の配信物はこれより十分小さい
inline constexpr std::uintmax_t max_static_file_bytes = 64ull * 1024 * 1024;

//WHATWG URL のパス解析と同じく、"." / ".." (と %2e の綴り) を解き、"\\" を区切りとして扱う
std::string url_normalize_path(std::string_view raw);

//path (要求の生のパス) に対する応答。web_dist は web/dist の絶対パス
portus::Reply serve_web(const std::filesystem::path& web_dist, const std::string& path);

//Portus のルータはワイルドカードを持たないので、段数ごとに GET の表を作る (/ と 1..max_depth 段)
std::vector<portus::RouteDef> web_routes(const std::filesystem::path& web_dist, std::size_t max_depth = 16);

}
