// Domain: project-access
#include "pf/local_access.hpp"

#include <algorithm>
#include <stdexcept>

#include "pf/origin.hpp"

namespace pf {

namespace {

//String.prototype.trim のうち ASCII の空白 (設定値は ASCII で書く前提)
std::string_view trim(std::string_view s) {
	const auto ws = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
	while (!s.empty() && ws(s.front())) s.remove_prefix(1);
	while (!s.empty() && ws(s.back())) s.remove_suffix(1);
	return s;
}

std::string upper(std::string_view s) {
	std::string out(s);
	for (char& c : out) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
	return out;
}

}

std::vector<std::string> parse_additional_origins(const std::optional<std::string>& value) {
	std::vector<std::string> out;
	if (!value) return out;
	std::string_view rest = *value;
	while (true) {
		const std::size_t comma = rest.find(',');
		const std::string entry(trim(rest.substr(0, comma)));
		const auto parsed = parse_http_origin(entry);
		if (!parsed || parsed->scheme != "https" || parsed->origin != entry) {
			throw std::invalid_argument("PRAEFORMA_ALLOWED_ORIGINS must contain comma-separated exact HTTPS origins");
		}
		if (std::find(out.begin(), out.end(), entry) == out.end()) out.push_back(entry);
		if (comma == std::string_view::npos) break;
		rest = rest.substr(comma + 1);
	}
	return out;
}

bool is_allowed_local_origin(std::string_view origin, std::string_view public_url, int port,
	const std::vector<std::string>& additional_allowed_origins) {
	const auto url = parse_http_origin(origin);
	if (!url || url->origin != origin) return false;
	if (url->scheme == "https"
		&& std::find(additional_allowed_origins.begin(), additional_allowed_origins.end(), origin) != additional_allowed_origins.end()) {
		return true;
	}
	if (url->scheme == "http" && url->port.value_or(80) == port
		&& (url->hostname == "127.0.0.1" || url->hostname == "localhost" || url->hostname == "[::1]")) {
		return true;
	}
	const auto external = parse_http_origin(public_url);
	return external && external->scheme == "https" && url->origin == external->origin;
}

bool requires_origin_header(std::string_view method) {
	const std::string m = upper(method);
	return !(m == "GET" || m == "HEAD" || m == "OPTIONS");
}

}
