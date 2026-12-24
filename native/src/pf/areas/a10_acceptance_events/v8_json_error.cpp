// Domain: acceptance-tracking
//V8 の src/json/json-parser.cc (JsonParser::ParseJsonValue・ReportUnexpectedToken) と同じ順に読み、最初の誤りの文言を作る。
//期待値は native/tools/gen-10-v8-json-error.mjs で Node から作り、native/tests/areas/10_v8_json_error_tests.cpp で比べる
#include "pf/areas/a10_acceptance_events/v8_json_error.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

#include "lapilli/json.hpp"
#include "lapilli/text.hpp"

namespace pf::json {

namespace {

//前後に見せる長さ (kMaxContextCharacters)。全体がこの 2 倍以下なら全体を見せる
constexpr std::size_t kContext = 10;

bool is_digit(char16_t c) { return c >= u'0' && c <= u'9'; }

bool is_hex(char16_t c) { return is_digit(c) || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F'); }

std::u16string ascii(std::string_view s) { return std::u16string(s.begin(), s.end()); }

class Scanner {
public:
	explicit Scanner(std::u16string_view text) : s_(text) {}

	//入れ子は自前の積み重ねで持つ (V8 と同じく、深さで落ちない)
	std::optional<std::u16string> run() {
		std::vector<char16_t> open;	//u'{' か u'['
		for (;;) {
			//値を 1 つ
			skip_ws();
			if (at_end()) return unexpected();
			const char16_t c = s_[pos_];
			bool complete = true;
			if (c == u'"') {
				if (!string()) return error_;
			} else if (c == u'-' || is_digit(c)) {
				if (!number()) return error_;
			} else if (c == u't') {
				if (!literal(u"true")) return error_;
			} else if (c == u'f') {
				if (!literal(u"false")) return error_;
			} else if (c == u'n') {
				if (!literal(u"null")) return error_;
			} else if (c == u'{') {
				++pos_;
				if (!accept(u'}')) {
					if (!key("Expected property name or '}'")) return error_;
					open.push_back(c);
					complete = false;
				}
			} else if (c == u'[') {
				++pos_;
				if (!accept(u']')) {
					open.push_back(c);
					complete = false;
				}
			} else {
				return unexpected();
			}
			//値が終わった: 続きか閉じ括弧
			while (complete) {
				if (open.empty()) {
					skip_ws();
					if (at_end()) return std::nullopt;
					return at_position("Unexpected non-whitespace character after JSON");
				}
				const bool object = open.back() == u'{';
				if (accept(u',')) {
					if (object && !key("Expected double-quoted property name")) return error_;
					break;
				}
				if (!accept(object ? u'}' : u']')) {
					return at_position(object ? "Expected ',' or '}' after property value" : "Expected ',' or ']' after array element");
				}
				open.pop_back();
			}
		}
	}

private:
	std::u16string_view s_;
	std::size_t pos_ = 0;
	std::u16string error_;

	bool at_end() const { return pos_ >= s_.size(); }

	void skip_ws() {
		while (!at_end() && (s_[pos_] == u' ' || s_[pos_] == u'\t' || s_[pos_] == u'\n' || s_[pos_] == u'\r')) ++pos_;
	}

	bool accept(char16_t c) {
		skip_ws();
		if (at_end() || s_[pos_] != c) return false;
		++pos_;
		return true;
	}

	bool fail(std::u16string message) {
		error_ = std::move(message);
		return false;
	}

	//"<what> in JSON at position 3 (line 1 column 4)"。改行は \n・\r・\r\n を 1 つと数える
	std::u16string at_position(std::string_view what) const {
		std::size_t line = 1, line_start = 0;
		for (std::size_t i = 0; i < pos_ && i < s_.size(); ++i) {
			if (s_[i] == u'\r' && i + 1 < pos_ && s_[i + 1] == u'\n') ++i;
			if (s_[i] == u'\r' || s_[i] == u'\n') {
				++line;
				line_start = i + 1;
			}
		}
		const std::string subject = what.ends_with("after JSON") ? std::string(what) : std::string(what) + " in JSON";
		return ascii(subject + " at position " + std::to_string(pos_) + " (line " + std::to_string(line) + " column " +
			std::to_string(pos_ - line_start + 1) + ")");
	}

	//文言を指定しない誤り (LookUpErrorMessageForJsonToken): 今の文字の種類で決まる
	std::u16string unexpected() const {
		if (at_end()) return u"Unexpected end of JSON input";
		const char16_t c = s_[pos_];
		if (c == u'-' || is_digit(c)) return at_position("Unexpected number");
		if (c == u'"') return at_position("Unexpected string");
		if (s_ == u"NaN" || s_ == u"Infinity" || s_ == u"undefined" || s_ == u"[object Object]") {
			return u"\"" + std::u16string(s_) + u"\" is not valid JSON";
		}
		std::u16string out = u"Unexpected token '";
		out += c;
		out += u"', ";
		const std::size_t size = s_.size();
		const bool shorten = size > 2 * kContext;
		const bool cut_front = shorten && pos_ >= kContext;
		const bool cut_back = shorten && pos_ < size - kContext;
		const std::size_t begin = cut_front ? pos_ - kContext : 0;
		const std::size_t end = cut_back ? pos_ + kContext : size;
		if (cut_front) out += u"...";
		out += u'"';
		out += s_.substr(begin, end - begin);
		out += u'"';
		if (cut_back) out += u"...";
		out += u" is not valid JSON";
		return out;
	}

	bool literal(std::u16string_view word) {
		for (const char16_t c : word) {
			if (at_end() || s_[pos_] != c) return fail(unexpected());
			++pos_;
		}
		return true;
	}

	//キーと ':'
	bool key(std::string_view expected) {
		skip_ws();
		if (at_end() || s_[pos_] != u'"') return fail(at_position(expected));
		if (!string()) return false;
		if (!accept(u':')) return fail(at_position("Expected ':' after property name"));
		return true;
	}

	bool string() {
		++pos_;
		for (;; ++pos_) {
			if (at_end()) return fail(at_position("Unterminated string"));
			const char16_t c = s_[pos_];
			if (c == u'"') {
				++pos_;
				return true;
			}
			if (c < 0x20) return fail(at_position("Bad control character in string literal"));
			if (c != u'\\') continue;
			++pos_;
			if (at_end()) return fail(unexpected());
			const char16_t e = s_[pos_];
			if (e == u'u') {
				for (int i = 0; i < 4; ++i) {
					++pos_;
					if (at_end() || !is_hex(s_[pos_])) return fail(at_position("Bad Unicode escape"));
				}
			} else if (e > 0xFF) {
				//V8 は Latin-1 の外の文字だけ、文言を指定しない誤りにする
				return fail(unexpected());
			} else if (std::u16string_view(u"\"\\/bfnrt").find(e) == std::u16string_view::npos) {
				return fail(at_position("Bad escaped character"));
			}
		}
	}

	bool digits() {
		const std::size_t begin = pos_;
		while (!at_end() && is_digit(s_[pos_])) ++pos_;
		return pos_ > begin;
	}

	bool number() {
		if (s_[pos_] == u'-') {
			++pos_;
			if (at_end() || !is_digit(s_[pos_])) return fail(at_position("No number after minus sign"));
		}
		if (s_[pos_] == u'0') {
			++pos_;
			if (!at_end() && is_digit(s_[pos_])) return fail(at_position("Unexpected number"));
		} else {
			digits();
		}
		if (!at_end() && s_[pos_] == u'.') {
			++pos_;
			if (!digits()) return fail(at_position("Unterminated fractional number"));
		}
		if (!at_end() && (s_[pos_] == u'e' || s_[pos_] == u'E')) {
			++pos_;
			if (!at_end() && (s_[pos_] == u'+' || s_[pos_] == u'-')) ++pos_;
			if (!digits()) return fail(at_position("Exponent part is missing a number"));
		}
		return true;
	}
};

bool is_high(char16_t c) { return c >= 0xD800 && c <= 0xDBFF; }
bool is_low(char16_t c) { return c >= 0xDC00 && c <= 0xDFFF; }

}

std::optional<std::u16string> v8_json_error(std::string_view utf8) {
	const std::u16string text = lapilli::text::to_utf16(utf8);
	return Scanner(text).run();
}

std::string utf16_to_utf8(std::u16string_view text) { return lapilli::text::to_utf8(text); }

std::string utf16_to_json(std::u16string_view text) {
	static constexpr char hex[] = "0123456789abcdef";
	std::string out = "\"";
	//対にならないサロゲートで切り、その間を普通に書く
	std::size_t begin = 0;
	const auto flush = [&](std::size_t end) {
		std::string quoted;
		lapilli::json::append_json_string(quoted, lapilli::text::to_utf8(text.substr(begin, end - begin)));
		out.append(quoted, 1, quoted.size() - 2);
	};
	for (std::size_t i = 0; i < text.size(); ++i) {
		const char16_t c = text[i];
		if (is_high(c) && i + 1 < text.size() && is_low(text[i + 1])) {
			++i;
			continue;
		}
		if (!is_high(c) && !is_low(c)) continue;
		flush(i);
		out += "\\u";
		for (int shift = 12; shift >= 0; shift -= 4) out += hex[(c >> shift) & 0xF];
		begin = i + 1;
	}
	flush(text.size());
	return out + "\"";
}

}
