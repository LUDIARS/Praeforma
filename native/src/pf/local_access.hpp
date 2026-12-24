// Domain: project-access
#pragma once
//個人用モードのアクセス判定 (server/src/lib/local-access.ts と同じ挙動)
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pf {

//PRAEFORMA_ALLOWED_ORIGINS (完全一致の HTTPS Origin の CSV)。未設定は空。不正なら std::invalid_argument (値は出さない)
std::vector<std::string> parse_additional_origins(const std::optional<std::string>& value);

//loopback の同一ポートと、設定した HTTPS の Origin (publicUrl・追加分) だけを受ける
bool is_allowed_local_origin(std::string_view origin, std::string_view public_url, int port,
	const std::vector<std::string>& additional_allowed_origins = {});

//状態を変える method (GET / HEAD / OPTIONS 以外) は Origin を必須にする
bool requires_origin_header(std::string_view method);

}
