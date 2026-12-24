// Domain: native-server
#include "pf/http/hono_query.hpp"

#include <cstdint>

namespace pf::http {

namespace {

int hex_value(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

//tryDecode: decodeURIComponent が投げたら、/(?:%[0-9A-Fa-f]{2})+/ の並びごとに読めるものだけ読む
std::string try_decode(std::string_view text) {
	if (auto all = decode_uri_component(text)) return *all;
	std::string out;
	std::size_t i = 0;
	while (i < text.size()) {
		if (!(text[i] == '%' && i + 2 < text.size() && hex_value(text[i + 1]) >= 0 && hex_value(text[i + 2]) >= 0)) {
			out.push_back(text[i++]);
			continue;
		}
		std::size_t end = i;
		while (end + 2 < text.size() && text[end] == '%' && hex_value(text[end + 1]) >= 0 && hex_value(text[end + 2]) >= 0) end += 3;
		const std::string_view run = text.substr(i, end - i);
		if (auto decoded = decode_uri_component(run)) out += *decoded;
		else out += run;
		i = end;
	}
	return out;
}

//_decodeURI
std::string decode_value(std::string_view value) {
	if (value.find_first_of("%+") == std::string_view::npos) return std::string(value);
	std::string v(value);
	for (char& c : v)
		if (c == '+') c = ' ';
	return v.find('%') != std::string::npos ? try_decode(v) : v;
}

}

std::optional<std::string> decode_uri_component(std::string_view text) {
	std::string out;
	std::size_t i = 0;
	while (i < text.size()) {
		if (text[i] != '%') {
			out.push_back(text[i++]);
			continue;
		}
		const auto byte_at = [&](std::size_t at) -> int {
			if (at + 2 >= text.size() || text[at] != '%') return -1;
			const int hi = hex_value(text[at + 1]), lo = hex_value(text[at + 2]);
			return hi < 0 || lo < 0 ? -1 : hi * 16 + lo;
		};
		const int b0 = byte_at(i);
		if (b0 < 0) return std::nullopt;
		if (b0 < 0x80) {
			out.push_back(static_cast<char>(b0));
			i += 3;
			continue;
		}
		//UTF-8 の先頭バイト。続きのバイト数と、最小値 (冗長な表現を弾く)
		int count = 0;
		std::uint32_t cp = 0, minimum = 0;
		if ((b0 & 0xE0) == 0xC0) { count = 1; cp = b0 & 0x1F; minimum = 0x80; }
		else if ((b0 & 0xF0) == 0xE0) { count = 2; cp = b0 & 0x0F; minimum = 0x800; }
		else if ((b0 & 0xF8) == 0xF0) { count = 3; cp = b0 & 0x07; minimum = 0x10000; }
		else return std::nullopt;
		std::string bytes(1, static_cast<char>(b0));
		std::size_t at = i + 3;
		for (int k = 0; k < count; ++k, at += 3) {
			const int b = byte_at(at);
			if (b < 0 || (b & 0xC0) != 0x80) return std::nullopt;
			cp = (cp << 6) | static_cast<std::uint32_t>(b & 0x3F);
			bytes.push_back(static_cast<char>(b));
		}
		if (cp < minimum || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return std::nullopt;
		out += bytes;
		i = at;
	}
	return out;
}

std::optional<std::string> hono_query(std::string_view raw_query, std::string_view key) {
	const std::string url = "?" + std::string(raw_query);
	const std::string amp = "&" + std::string(key);
	//名前に % も + も無いキーは、そのままの名前を前から探す (先頭のキーか、"&key")
	std::size_t at = 0;
	if (url.compare(1, key.size(), key) != 0) at = url.find(amp, 1);
	while (at != std::string::npos) {
		const std::size_t after = at + key.size() + 1;
		if (after < url.size() && url[after] == '=') {
			const std::size_t start = after + 1;
			const std::size_t end = url.find('&', start);
			return decode_value(std::string_view(url).substr(start, end == std::string::npos ? std::string::npos : end - start));
		}
		if (after >= url.size() || url[after] == '&') return std::string();
		at = url.find(amp, at + 1);
	}
	if (url.find_first_of("%+") == std::string::npos) return std::nullopt;
	//名前をデコードして前から探す (最初の値が勝つ)
	std::size_t key_index = 0;
	while (key_index != std::string::npos) {
		const std::size_t next = url.find('&', key_index + 1);
		std::size_t value_index = url.find('=', key_index);
		if (value_index != std::string::npos && next != std::string::npos && value_index > next) value_index = std::string::npos;
		const std::size_t name_end = value_index != std::string::npos ? value_index : next;
		const std::string name = decode_value(std::string_view(url).substr(key_index + 1,
			name_end == std::string::npos ? std::string::npos : name_end - key_index - 1));
		key_index = next;
		if (name.empty()) continue;
		if (name != key) continue;
		if (value_index == std::string::npos) return std::string();
		return decode_value(std::string_view(url).substr(value_index + 1, next == std::string::npos ? std::string::npos : next - value_index - 1));
	}
	return std::nullopt;
}

}
