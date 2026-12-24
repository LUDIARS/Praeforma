// Domain: native-server
#pragma once
//UTF-16 の列とコードポイントの列の変換。JS の文字列の処理を写す所が共用する
#include <string>
#include <string_view>

namespace pf::text {

//対になるサロゲートを 1 つのコードポイントにする。対にならないものはそのまま 1 つ (JS の文字列の反復と同じ)
std::u32string to_code_points(std::u16string_view units);

//コードポイントを UTF-16 で書き足す。サロゲートの値もそのまま書く
void append_utf16(std::u16string& out, char32_t code_point);

}
