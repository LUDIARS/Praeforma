// Domain: native-server
#include "pf/text/code_points.hpp"

#include <cstddef>

namespace pf::text {

namespace {

constexpr char32_t kSupplementary = 0x10000;	//ここから上は UTF-16 で 2 つになる
constexpr char32_t kHighFirst = 0xD800;
constexpr char32_t kHighLast = 0xDBFF;
constexpr char32_t kLowFirst = 0xDC00;
constexpr char32_t kLowLast = 0xDFFF;

}

std::u32string to_code_points(std::u16string_view units) {
	std::u32string out;
	out.reserve(units.size());
	for (std::size_t i = 0; i < units.size(); ++i) {
		const char32_t unit = units[i];
		const char32_t next = i + 1 < units.size() ? units[i + 1] : U'\0';
		if (unit >= kHighFirst && unit <= kHighLast && next >= kLowFirst && next <= kLowLast) {
			out.push_back(kSupplementary + ((unit - kHighFirst) << 10) + (next - kLowFirst));
			++i;
		} else {
			out.push_back(unit);
		}
	}
	return out;
}

void append_utf16(std::u16string& out, char32_t code_point) {
	if (code_point >= kSupplementary) {
		const char32_t offset = code_point - kSupplementary;
		out.push_back(static_cast<char16_t>(kHighFirst + (offset >> 10)));
		out.push_back(static_cast<char16_t>(kLowFirst + (offset & 0x3FF)));
	} else {
		out.push_back(static_cast<char16_t>(code_point));
	}
}

}
