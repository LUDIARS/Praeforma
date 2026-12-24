// Domain: native-server
#pragma once
//数の変換の共通部品 (AIFormat §C2.2・§C2.6)。文字列は全体が数でなければ失敗にし、縮める変換は値が変わったら失敗にする
#include <charconv>
#include <concepts>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace pf {

namespace detail {
template <class T>
T parse_whole(std::string_view text) {
	T value{};
	const char* const end = text.data() + text.size();
	const auto [ptr, ec] = std::from_chars(text.data(), end, value);
	if (ec != std::errc{} || ptr != end) throw std::invalid_argument("not a number: \"" + std::string(text) + "\"");
	return value;
}
}

//整数・numeric・double の文字列 (Postgres のテキスト出力)。ロケールに依存しない。読めなければ std::invalid_argument
inline double to_number(std::string_view text) { return detail::parse_whole<double>(text); }
inline std::int64_t to_int64(std::string_view text) { return detail::parse_whole<std::int64_t>(text); }

//値が変わらないときだけ縮める。変わるなら std::range_error
template <std::integral To, std::integral From>
To checked_narrow(From value) {
	if (!std::in_range<To>(value)) throw std::range_error("integer out of range");
	return static_cast<To>(value);
}

}
