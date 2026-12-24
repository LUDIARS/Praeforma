// Domain: native-server
#pragma once
//Hono の c.req.json() と同じ読み方: 本文を UTF-8 として読み (壊れた並びは U+FFFD、先頭の BOM は捨てる)、JSON.parse する。
//lapilli::json::parse (nlohmann) との違い:
//  - 数は JS と同じく全部 double (1e400 は Infinity、大きな整数は丸める)
//  - 対にならないサロゲートのエスケープも受ける。UTF-8 では表せないので U+FFFD にする
//    (Node 版も node-postgres に渡すときに U+FFFD になるので、保存される値は同じ)
//  - 同じキーは後の値が勝ち、位置は最初のキーのまま (JS のオブジェクトと同じ)
#include <optional>
#include <string_view>

#include "lapilli/json.hpp"

namespace pf::json {

//読めなければ空 (c.req.json().catch(() => null) の null)
std::optional<lapilli::Json> js_parse_body(std::string_view bytes);

}
