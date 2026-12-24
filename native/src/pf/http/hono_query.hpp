// Domain: native-server
#pragma once
//Hono の c.req.query(key) と同じ読み方 (hono/utils/url の getQueryParam)。
//  - 同じキーは最初の値
//  - 値は + を空白にしてから decodeURIComponent。壊れた %XX は、読める並びだけを読む (tryDecode)
//Portus の ctx.query はクエリ・ボディ・パス変数を混ぜ、同じキーは後勝ちなので使わない。
//  Hono (4.13) は URL 全体の % / + の有無で名前をデコードして探し直すかを決める。ここではクエリの部分だけを見る
//  (パスにだけ % がある要求でも、デコードの要らない名前の結果は変わらない)
#include <optional>
#include <string>
#include <string_view>

namespace pf::http {

std::optional<std::string> hono_query(std::string_view raw_query, std::string_view key);

//decodeURIComponent。壊れていれば空 (URIError)
std::optional<std::string> decode_uri_component(std::string_view text);

}
