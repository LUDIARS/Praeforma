// Domain: reference-materials
#pragma once
//参照資料の本文の取得 (server/src/routes/reference-content.ts と lib/confluence-*.ts)。DB は使わない
#include <string>
#include <string_view>

#include "lapilli/json.hpp"

namespace pf::references {

//失敗したら ok = false と、応答の message に出る文言。title は相手の JSON の値をそのまま持つ
struct ContentResult {
	bool ok = false;
	std::u16string message;	//V8 の文言は絵文字の片方で切れることがあるので UTF-16 で持つ
	std::string markdown;
	lapilli::Json title;
};

//Node は応答の始まりと本文の途切れを undici の既定 (300 秒) で打ち切る。C++ は全体で同じ長さにする
inline constexpr int open_ended_timeout_ms = 300'000;

ContentResult fetch_notion(const std::string& url);
ContentResult fetch_google_docs(const std::string& url);
//資料の URL が設定した origin の外なら、外へ繋ぐ前に AppError を投げる
ContentResult fetch_confluence(const std::string& url);

//資格情報を付けてよい要求の URL を作る (lib/confluence-request.ts)。origin と資料の URL の両方を確かめる。だめなら AppError
std::string build_confluence_request(const std::string& url, const std::string& origin);
//Confluence の storage 形式 (HTML) を文字だけにする
std::string confluence_text(std::string_view storage);

}
