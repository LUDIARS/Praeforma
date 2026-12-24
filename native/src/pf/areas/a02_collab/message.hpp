// Domain: collaborative-editing
#pragma once
//クライアントから届く 1 通を読む (server/src/ws/collab.ts の message ハンドラの、JSON.parse と型の確認)
#include <optional>
#include <string>
#include <string_view>

namespace pf::collab {

//型が違う値は Node 版の typeof の確認と同じく「無い」として扱う
struct Message {
	bool is_json = false;	//JSON.parse が通った
	bool is_null = false;	//値が null
	std::optional<std::string> type;
	std::optional<std::string> token;
	std::optional<std::string> op;
	std::optional<std::string> target_kind;
	std::optional<std::string> target_id;
	std::optional<std::string> payload;	//JSON.stringify(payload)。無い・null なら空
	std::optional<double> prev_version;
};

//bytes は 1 通の中身 (バイナリのフレームも文字列として読む。壊れた UTF-8 は U+FFFD)
Message parse_message(std::string_view bytes);

//node-postgres が text の値として送る形。対にならないサロゲートは U+FFFD にする。NUL を含むと Postgres が拒むので例外
std::string db_text(std::string_view value);

}
