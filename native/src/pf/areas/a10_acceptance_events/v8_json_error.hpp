// Domain: acceptance-tracking
#pragma once
//JSON.parse が投げる SyntaxError の message (Node 22 の V8) を写す。JSON の値は作らない (値は json/js_parse.hpp で読む)。
//  使う側: 受け入れの式の `bad_expression: <message>`、Studio・会話の llm_bad_json の detail.reason
//  (reason は String(e) なので、頭に "SyntaxError: " を付ける)
//
//  if (const auto reason = pf::json::v8_json_error(text)) → 読めない。pf::json::utf16_to_utf8(*reason) を保存・表示に使う
//
//message は UTF-16 で返す。前後の切り取りは UTF-16 の単位なので、絵文字の途中で切れると対にならないサロゲートが残る。
//応答の本文 (JSON.stringify) では \ud83d のような表記に、Postgres や stdout へ渡すと U+FFFD になる
#include <optional>
#include <string>
#include <string_view>

namespace pf::json {

//JSON.parse(text) が投げる message。読めれば空。text は UTF-8 (壊れた並びは U+FFFD として読む。先頭の BOM は捨てない)
std::optional<std::u16string> v8_json_error(std::string_view utf8);

//Node が UTF-8 で書き出したときと同じ (対にならないサロゲートは U+FFFD)
std::string utf16_to_utf8(std::u16string_view text);

//JSON.stringify(text) と同じ (引用符つき。対にならないサロゲートは \udXXX の表記)
std::string utf16_to_json(std::u16string_view text);

}
