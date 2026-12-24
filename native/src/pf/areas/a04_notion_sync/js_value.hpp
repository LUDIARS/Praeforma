// Domain: notion-sync
#pragma once
//上流 (Notion) の JSON を、Node 版の書き方 (a.b と a?.b) と同じ条件で読む。nullptr は undefined
//  形の崩れた応答で「結果が分からない」(NotionRequestError) と「想定外」(TypeError → notion_sync_failed) が Node 版と同じに分かれるようにする
#include <optional>
#include <string>
#include <string_view>

#include "lapilli/json.hpp"

namespace pf::notion::js {

using lapilli::Json;

inline bool nullish(const Json* v) { return !v || v->is_null(); }
//v.key。v が null / undefined なら TypeError に当たる std::runtime_error
const Json* get(const Json* v, const std::string& key);
//v?.key
inline const Json* opt(const Json* v, const std::string& key) { return nullish(v) ? nullptr : get(v, key); }
bool truthy(const Json* v);
//文字列ならその値。それ以外は空
std::optional<std::string> text(const Json* v);
bool equals(const Json* v, std::string_view expected);
//Array#join が要素に使う変換 (null / undefined は空文字)
std::string joined(const Json* v);
//配列でなければ TypeError に当たる std::runtime_error
const Json& array(const Json* v);

//Date.parse のうち ISO 8601 の形 (Notion と自分が書いた値の形)。読めなければ空 (NaN)
std::optional<double> date_parse(std::string_view text);
std::optional<double> date_parse(const Json* v);
//new Date(ms).toISOString() (小数は切り捨て)
std::string iso(double ms);

}
