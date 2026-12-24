// Domain: reference-materials
#pragma once
//new URL(text) (基準の URL なし) と同じ読み方。外部資料の URL の検査 (z.string().url()) と Confluence の origin の判定に使う
//  lapilli::url は国際化ドメイン名を拒み、特別でない scheme のホストを検査しないので、受ける・拒むを Node にそろえるためにここで読む
//  期待値は native/tools/gen-09-references.mjs が Node の URL から作る
#include <optional>
#include <string>
#include <string_view>

namespace pf::references {

struct WhatwgUrl {
	std::string protocol;	//"https:"
	std::string username;
	std::string password;
	std::string hostname;	//IPv6 は [] 付き。国際化ドメイン名は punycode
	std::string port;		//既定のポートなら空
	std::string pathname;
	std::string search;		//"" か "?…"
	std::string hash;		//"" か "#…"
	std::string origin;		//http(s)・ws(s)・ftp・blob: の中身のほかは "null"
};

//読めない (new URL が投げる) なら空
std::optional<WhatwgUrl> parse_whatwg_url(std::string_view text);

}
