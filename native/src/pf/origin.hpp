// Domain: project-access
#pragma once
//WHATWG URL のうち、Origin の判定に要る部分 (scheme・host・port・origin) だけを読む
//  正規化できない入力 (userinfo・非 ASCII・% を含むホスト・IPv6 の省略形の違いなど) は読めない扱いにする
//  呼び出し側は「入力 == 正規化した origin」で比べるので、読めない入力はどれも拒否側に倒れる
#include <optional>
#include <string>
#include <string_view>

namespace pf {

struct ParsedOrigin {
	std::string scheme;		//小文字。http / https のどちらか
	std::string hostname;	//小文字。IPv6 は [] 付き
	std::optional<int> port;	//既定ポート (http 80 / https 443) なら空
	std::string origin;		//scheme://hostname[:port]
};

//http(s) の URL を読む。パス・クエリ・フラグメントは捨てる。読めなければ空
std::optional<ParsedOrigin> parse_http_origin(std::string_view url);

}
