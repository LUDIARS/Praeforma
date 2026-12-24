// Domain: native-server
#include "pf/json/js_parse.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>
#include <cstdlib>
#include <string>

#include "lapilli/text.hpp"

namespace pf::json {

namespace {

using lapilli::Json;

//入れ子の上限 (V8 の JSON.parse は事実上無制限。ここはスタックを守るための値)
constexpr int kMaxDepth = 4096;

class Parser {
public:
	explicit Parser(std::string_view text) : s_(text) {}

	std::optional<Json> run() {
		Json value;
		skip_ws();
		if (!parse_value(value, 0)) return std::nullopt;
		skip_ws();
		if (pos_ != s_.size()) return std::nullopt;
		return value;
	}

private:
	std::string_view s_;
	std::size_t pos_ = 0;

	void skip_ws() {
		while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) ++pos_;
	}

	bool literal(std::string_view word) {
		if (s_.substr(pos_, word.size()) != word) return false;
		pos_ += word.size();
		return true;
	}

	bool parse_value(Json& out, int depth) {
		if (depth > kMaxDepth || pos_ >= s_.size()) return false;
		switch (s_[pos_]) {
		case '{': return parse_object(out, depth);
		case '[': return parse_array(out, depth);
		case '"': {
			std::string str;
			if (!parse_string(str)) return false;
			out = std::move(str);
			return true;
		}
		case 't': out = true; return literal("true");
		case 'f': out = false; return literal("false");
		case 'n': out = nullptr; return literal("null");
		default: return parse_number(out);
		}
	}

	//JS のオブジェクトは配列の添字になるキー ("0"〜"4294967294" の正準形) を数の昇順で先に、残りを入れた順に並べる
	static std::optional<std::uint32_t> array_index(const std::string& key) {
		if (key.empty() || key.size() > 10 || (key.size() > 1 && key[0] == '0')) return std::nullopt;
		std::uint64_t n = 0;
		for (const char c : key) {
			if (c < '0' || c > '9') return std::nullopt;
			n = n * 10 + static_cast<std::uint64_t>(c - '0');
		}
		if (n >= 4294967295ULL) return std::nullopt;
		return static_cast<std::uint32_t>(n);
	}

	static void order_like_js(Json& object) {
		std::vector<std::pair<std::uint32_t, std::string>> indices;
		for (auto it = object.begin(); it != object.end(); ++it)
			if (const auto n = array_index(it.key())) indices.emplace_back(*n, it.key());
		if (indices.empty()) return;
		std::sort(indices.begin(), indices.end());
		Json ordered = Json::object();
		for (const auto& [n, key] : indices) ordered[key] = std::move(object[key]);
		for (auto it = object.begin(); it != object.end(); ++it)
			if (!array_index(it.key())) ordered[it.key()] = std::move(it.value());
		object = std::move(ordered);
	}

	bool parse_object(Json& out, int depth) {
		++pos_;
		out = Json::object();
		skip_ws();
		if (pos_ < s_.size() && s_[pos_] == '}') {
			++pos_;
			return true;
		}
		for (;;) {
			skip_ws();
			if (pos_ >= s_.size() || s_[pos_] != '"') return false;
			std::string key;
			if (!parse_string(key)) return false;
			skip_ws();
			if (pos_ >= s_.size() || s_[pos_] != ':') return false;
			++pos_;
			skip_ws();
			Json value;
			if (!parse_value(value, depth + 1)) return false;
			//同じキーは値だけ置き換える (位置は最初のまま)
			out[key] = std::move(value);
			skip_ws();
			if (pos_ >= s_.size()) return false;
			if (s_[pos_] == ',') {
				++pos_;
				continue;
			}
			if (s_[pos_] == '}') {
				++pos_;
				order_like_js(out);
				return true;
			}
			return false;
		}
	}

	bool parse_array(Json& out, int depth) {
		++pos_;
		out = Json::array();
		skip_ws();
		if (pos_ < s_.size() && s_[pos_] == ']') {
			++pos_;
			return true;
		}
		for (;;) {
			skip_ws();
			Json value;
			if (!parse_value(value, depth + 1)) return false;
			out.push_back(std::move(value));
			skip_ws();
			if (pos_ >= s_.size()) return false;
			if (s_[pos_] == ',') {
				++pos_;
				continue;
			}
			if (s_[pos_] == ']') {
				++pos_;
				return true;
			}
			return false;
		}
	}

	static void append_utf8(std::string& out, char32_t cp) {
		if (cp < 0x80) {
			out.push_back(static_cast<char>(cp));
		} else if (cp < 0x800) {
			out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
			out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
		} else if (cp < 0x10000) {
			out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
			out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
		} else {
			out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
			out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
		}
	}

	bool hex4(char32_t& out) {
		if (pos_ + 4 > s_.size()) return false;
		out = 0;
		for (int i = 0; i < 4; ++i) {
			const char c = s_[pos_ + i];
			out <<= 4;
			if (c >= '0' && c <= '9') out |= static_cast<char32_t>(c - '0');
			else if (c >= 'a' && c <= 'f') out |= static_cast<char32_t>(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F') out |= static_cast<char32_t>(c - 'A' + 10);
			else return false;
		}
		pos_ += 4;
		return true;
	}

	bool parse_string(std::string& out) {
		++pos_;
		while (pos_ < s_.size()) {
			const unsigned char c = static_cast<unsigned char>(s_[pos_]);
			if (c == '"') {
				++pos_;
				return true;
			}
			if (c < 0x20) return false;
			if (c != '\\') {
				out.push_back(static_cast<char>(c));
				++pos_;
				continue;
			}
			if (++pos_ >= s_.size()) return false;
			const char e = s_[pos_++];
			switch (e) {
			case '"': out.push_back('"'); break;
			case '\\': out.push_back('\\'); break;
			case '/': out.push_back('/'); break;
			case 'b': out.push_back('\b'); break;
			case 'f': out.push_back('\f'); break;
			case 'n': out.push_back('\n'); break;
			case 'r': out.push_back('\r'); break;
			case 't': out.push_back('\t'); break;
			case 'u': {
				char32_t cp = 0;
				if (!hex4(cp)) return false;
				if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 6 <= s_.size() && s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
					const std::size_t save = pos_;
					pos_ += 2;
					char32_t low = 0;
					if (hex4(low) && low >= 0xDC00 && low <= 0xDFFF) {
						append_utf8(out, 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00));
						break;
					}
					pos_ = save;
				}
				//対にならないサロゲート
				append_utf8(out, cp >= 0xD800 && cp <= 0xDFFF ? 0xFFFD : cp);
				break;
			}
			default: return false;
			}
		}
		return false;
	}

	bool parse_number(Json& out) {
		const std::size_t start = pos_;
		if (pos_ < s_.size() && s_[pos_] == '-') ++pos_;
		if (pos_ >= s_.size()) return false;
		if (s_[pos_] == '0') {
			++pos_;
		} else if (s_[pos_] >= '1' && s_[pos_] <= '9') {
			while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
		} else {
			return false;
		}
		if (pos_ < s_.size() && s_[pos_] == '.') {
			++pos_;
			const std::size_t digits = pos_;
			while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
			if (pos_ == digits) return false;
		}
		if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
			++pos_;
			if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
			const std::size_t digits = pos_;
			while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
			if (pos_ == digits) return false;
		}
		//strtod は最近接の丸めで、JS の数値の読み方と同じ。桁あふれは ±HUGE_VAL (= ±Infinity)
		const std::string token(s_.substr(start, pos_ - start));
		out = std::strtod(token.c_str(), nullptr);
		return true;
	}
};

}

std::optional<lapilli::Json> js_parse_body(std::string_view bytes) {
	std::string text = lapilli::text::sanitize_utf8(bytes);
	//TextDecoder は先頭の BOM を捨てる
	if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
	return Parser(text).run();
}

}
