// Domain: native-server
#include "pf/text/js_nfkc.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

#include "lapilli/text.hpp"

namespace pf::text {

namespace {

struct Decomposition {
	char32_t from;
	std::uint32_t offset;
	std::uint32_t count;
};

struct CombiningRank {
	char32_t cp;
	int rank;
};

struct Composition {
	char32_t first;
	char32_t second;
	char32_t composed;
};

#include "pf/text/js_nfkc_table.inc"

//ハングル音節 (Unicode 3.12 の計算)
constexpr char32_t kSBase = 0xAC00, kLBase = 0x1100, kVBase = 0x1161, kTBase = 0x11A7;
constexpr char32_t kLCount = 19, kVCount = 21, kTCount = 28, kNCount = kVCount * kTCount, kSCount = kLCount * kNCount;

bool is_hangul_syllable(char32_t cp) { return cp >= kSBase && cp < kSBase + kSCount; }

int combining_rank(char32_t cp) {
	const auto* end = std::end(kCombiningRanks);
	const auto* it = std::lower_bound(std::begin(kCombiningRanks), end, cp, [](const CombiningRank& r, char32_t v) { return r.cp < v; });
	return it != end && it->cp == cp ? it->rank : 0;
}

void decompose(char32_t cp, std::vector<char32_t>& out) {
	if (is_hangul_syllable(cp)) {
		const char32_t s = cp - kSBase;
		out.push_back(kLBase + s / kNCount);
		out.push_back(kVBase + (s % kNCount) / kTCount);
		if (s % kTCount != 0) out.push_back(kTBase + s % kTCount);
		return;
	}
	const auto* end = std::end(kDecompositions);
	const auto* it = std::lower_bound(std::begin(kDecompositions), end, cp, [](const Decomposition& d, char32_t v) { return d.from < v; });
	if (it == end || it->from != cp) {
		out.push_back(cp);
		return;
	}
	out.insert(out.end(), kDecompositionData + it->offset, kDecompositionData + it->offset + it->count);
}

bool compose(char32_t first, char32_t second, char32_t& composed) {
	if (first >= kLBase && first < kLBase + kLCount && second >= kVBase && second < kVBase + kVCount) {
		composed = kSBase + ((first - kLBase) * kVCount + (second - kVBase)) * kTCount;
		return true;
	}
	if (is_hangul_syllable(first) && (first - kSBase) % kTCount == 0 && second > kTBase && second < kTBase + kTCount) {
		composed = first + (second - kTBase);
		return true;
	}
	const auto* end = std::end(kCompositions);
	const auto* it = std::lower_bound(std::begin(kCompositions), end, std::pair{ first, second },
		[](const Composition& c, const std::pair<char32_t, char32_t>& v) { return c.first < v.first || (c.first == v.first && c.second < v.second); });
	if (it == end || it->first != first || it->second != second) return false;
	composed = it->composed;
	return true;
}

//UTF-16 の列をコードポイントに (対にならないサロゲートはそのまま 1 つ。JS の normalize と同じく素通しする)
std::vector<char32_t> code_points(std::u16string_view s) {
	std::vector<char32_t> out;
	out.reserve(s.size());
	for (std::size_t i = 0; i < s.size(); ++i) {
		const char16_t c = s[i];
		if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
			out.push_back(0x10000 + ((char32_t(c) - 0xD800) << 10) + (char32_t(s[i + 1]) - 0xDC00));
			++i;
		} else {
			out.push_back(c);
		}
	}
	return out;
}

void append(std::u16string& out, char32_t cp) {
	if (cp >= 0x10000) {
		cp -= 0x10000;
		out.push_back(char16_t(0xD800 + (cp >> 10)));
		out.push_back(char16_t(0xDC00 + (cp & 0x3FF)));
	} else {
		out.push_back(char16_t(cp));
	}
}

}  // namespace

std::string js_nfkc(std::string_view utf8) {
	const std::vector<char32_t> input = code_points(lapilli::text::to_utf16(utf8));
	//1. 互換分解
	std::vector<char32_t> d;
	d.reserve(input.size());
	for (const char32_t cp : input) decompose(cp, d);
	//2. 正準順序 (結合クラスが 0 でない連続を、結合クラスで安定に並べる)
	for (std::size_t i = 1; i < d.size(); ++i) {
		const int r = combining_rank(d[i]);
		if (r == 0) continue;
		std::size_t j = i;
		while (j > 0 && combining_rank(d[j - 1]) > r) {
			std::swap(d[j - 1], d[j]);
			--j;
		}
	}
	//3. 正準合成 (UAX #15)。間に結合クラス 0 か、同じ以上の結合クラスの文字があれば遮られる
	std::vector<char32_t> res;
	res.reserve(d.size());
	std::size_t starter = 0;
	bool has_starter = false;
	int last_rank = 0;
	for (const char32_t cp : d) {
		const int r = combining_rank(cp);
		if (has_starter) {
			const bool adjacent = res.size() - 1 == starter;
			char32_t composed = 0;
			if ((adjacent || (last_rank != 0 && last_rank < r)) && compose(res[starter], cp, composed)) {
				res[starter] = composed;
				continue;
			}
		}
		if (r == 0) {
			starter = res.size();
			has_starter = true;
		}
		last_rank = r;
		res.push_back(cp);
	}
	std::u16string out;
	out.reserve(res.size());
	for (const char32_t cp : res) append(out, cp);
	return lapilli::text::to_utf8(out);
}

}  // namespace pf::text
