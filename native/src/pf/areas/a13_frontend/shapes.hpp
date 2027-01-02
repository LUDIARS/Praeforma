// Domain: declared-frontend
#pragma once
//操作の入力と答えの形。短い書き方 ("text:200" "=a|b" "text?" ["text"] {"名前?": …}) を JSON Schema の形に広げ、値を照らす
//  短い書き方は Concordia の ui/tools/shapes.mjs と同じ。サービスのリポに置いた答えの形も、これで読む
//Thread-safety: 状態を持たない
#include <optional>
#include <string>
#include <string_view>

#include "lapilli/json.hpp"

namespace pf::frontend {

using lapilli::Json;

//書き方が違えば std::invalid_argument
Json expand_shape(const Json& spec, const std::string& at = "");
//入力の形。書いていない名前は受けない
Json expand_input(const Json& fields, const std::string& at = "");

//value が schema に合わない最初の所。合えば空
std::optional<std::string> mismatch(const Json& schema, const Json& value, const std::string& at = "");

//path ("teams[].name") が指す所の形。形が決まっていない所から先は空の形、書いていない欄なら nullptr
const Json* shape_at(const Json& schema, std::string_view path);

//人が読む型の言葉 ("文字"、"整数 (空あり)"、"open か closed")
std::string type_words(const Json& schema);

}
