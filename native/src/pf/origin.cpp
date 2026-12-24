// Domain: project-access
#include "pf/origin.hpp"

#include <cctype>

namespace pf {

namespace {

char lower(char c) {
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }

//登録名のホスト。英数字・'-'・'.'・'_' だけを受ける (非 ASCII・% は IDNA / 復号が要るので読まない)
bool read_reg_name(std::string_view text, std::string& out) {
	if (text.empty()) return false;
	for (char c : text) {
		if (!(is_alpha(c) || is_digit(c) || c == '-' || c == '.' || c == '_')) return false;
		out.push_back(lower(c));
	}
	return true;
}

//[...] の IPv6。16 進・':'・'.' だけを受け、正規化 (省略形の統一) はしない
bool read_ipv6(std::string_view text, std::string& out) {
	if (text.size() < 3 || text.front() != '[' || text.back() != ']') return false;
	out.push_back('[');
	for (char c : text.substr(1, text.size() - 2)) {
		if (!(is_digit(c) || (lower(c) >= 'a' && lower(c) <= 'f') || c == ':' || c == '.')) return false;
		out.push_back(lower(c));
	}
	out.push_back(']');
	return true;
}

}

std::optional<ParsedOrigin> parse_http_origin(std::string_view url) {
	const std::size_t sep = url.find("://");
	if (sep == std::string_view::npos || sep == 0) return std::nullopt;
	ParsedOrigin out;
	for (char c : url.substr(0, sep)) {
		if (!(is_alpha(c) || is_digit(c) || c == '+' || c == '-' || c == '.')) return std::nullopt;
		out.scheme.push_back(lower(c));
	}
	if (out.scheme != "http" && out.scheme != "https") return std::nullopt;

	const std::string_view rest = url.substr(sep + 3);
	const std::size_t end = rest.find_first_of("/?#");
	const std::string_view authority = rest.substr(0, end);
	if (authority.find('@') != std::string_view::npos) return std::nullopt;

	std::string_view host = authority;
	std::string_view port_text;
	bool has_port = false;
	if (!authority.empty() && authority.front() == '[') {
		const std::size_t close = authority.find(']');
		if (close == std::string_view::npos) return std::nullopt;
		host = authority.substr(0, close + 1);
		const std::string_view after = authority.substr(close + 1);
		if (!after.empty()) {
			if (after.front() != ':') return std::nullopt;
			has_port = true;
			port_text = after.substr(1);
		}
		if (!read_ipv6(host, out.hostname)) return std::nullopt;
	} else {
		const std::size_t colon = authority.find(':');
		if (colon != std::string_view::npos) {
			host = authority.substr(0, colon);
			has_port = true;
			port_text = authority.substr(colon + 1);
		}
		if (!read_reg_name(host, out.hostname)) return std::nullopt;
	}

	if (has_port && !port_text.empty()) {
		long value = 0;
		for (char c : port_text) {
			if (!is_digit(c)) return std::nullopt;
			value = value * 10 + (c - '0');
			if (value > 65535) return std::nullopt;
		}
		const int default_port = out.scheme == "http" ? 80 : 443;
		if (value != default_port) out.port = static_cast<int>(value);
	}

	out.origin = out.scheme + "://" + out.hostname;
	if (out.port) out.origin += ":" + std::to_string(*out.port);
	return out;
}

}
