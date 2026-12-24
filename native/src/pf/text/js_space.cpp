// Domain: native-server
#include "pf/text/js_space.hpp"

#include "lapilli/text.hpp"

namespace pf::text {

bool is_js_space(char32_t c) {
	switch (c) {
	case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x20: case 0xA0: case 0x1680:
	case 0x2028: case 0x2029: case 0x202F: case 0x205F: case 0x3000: case 0xFEFF:
		return true;
	default:
		return c >= 0x2000 && c <= 0x200A;
	}
}

std::vector<std::string> js_split_whitespace(std::string_view utf8) {
	//空白はどれも BMP の 1 単位なので、UTF-16 の単位で切ればサロゲートの対は割れない
	const std::u16string s = lapilli::text::to_utf16(utf8);
	std::vector<std::string> out;
	std::u16string word;
	for (const char16_t c : s) {
		if (is_js_space(c)) {
			if (!word.empty()) out.push_back(lapilli::text::to_utf8(word));
			word.clear();
		} else {
			word.push_back(c);
		}
	}
	if (!word.empty()) out.push_back(lapilli::text::to_utf8(word));
	return out;
}

}
