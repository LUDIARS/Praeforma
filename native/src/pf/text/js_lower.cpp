// Domain: native-server
#include "pf/text/js_lower.hpp"

#include <algorithm>
#include <cstdint>

#include "lapilli/text.hpp"
#include "pf/text/code_points.hpp"

namespace pf::text {

namespace {

struct LowerMap {
	char32_t from;
	int count;
	char32_t to[3];
};

struct CodeRange {
	char32_t first;
	char32_t last;
};

#include "pf/text/js_lower_table.inc"

template <std::size_t N>
bool in_ranges(const CodeRange (&ranges)[N], char32_t cp) {
	const auto* end = ranges + N;
	const auto* it = std::upper_bound(ranges, end, cp, [](char32_t v, const CodeRange& r) { return v < r.first; });
	return it != ranges && cp <= (it - 1)->last;
}

const LowerMap* find_map(char32_t cp) {
	const auto* end = std::end(kLowerMaps);
	const auto* it = std::lower_bound(std::begin(kLowerMaps), end, cp, [](const LowerMap& m, char32_t v) { return m.from < v; });
	return it != end && it->from == cp ? it : nullptr;
}

bool is_cased(char32_t cp) { return in_ranges(kCased, cp); }
bool is_case_ignorable(char32_t cp) { return in_ranges(kCaseIgnorable, cp); }

//ICU の Final_Sigma: 前に Cased (間は Case_Ignorable のみ) があり、後ろに Cased が続かない
bool final_sigma(std::u32string_view cps, std::size_t at) {
	bool before = false;
	for (std::size_t i = at; i-- > 0;) {
		if (is_case_ignorable(cps[i])) continue;
		before = is_cased(cps[i]);
		break;
	}
	if (!before) return false;
	for (std::size_t i = at + 1; i < cps.size(); ++i) {
		if (is_case_ignorable(cps[i])) continue;
		return !is_cased(cps[i]);
	}
	return true;
}

}

std::string js_to_lower(std::string_view utf8) {
	const auto cps = to_code_points(lapilli::text::to_utf16(utf8));
	std::u16string out;
	out.reserve(cps.size());
	for (std::size_t i = 0; i < cps.size(); ++i) {
		const char32_t cp = cps[i];
		if (cp == 0x03A3) {
			append_utf16(out, final_sigma(cps, i) ? 0x03C2 : 0x03C3);
		} else if (const auto* m = find_map(cp)) {
			for (int k = 0; k < m->count; ++k) append_utf16(out, m->to[k]);
		} else {
			append_utf16(out, cp);
		}
	}
	return lapilli::text::to_utf8(out);
}

}
