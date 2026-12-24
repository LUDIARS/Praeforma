// Domain: native-server
#include "pf/net/outbound.hpp"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>
#include <vector>

#include "lapilli/text.hpp"
#include "pf/config.hpp"
#include "pf/http/static_web.hpp"
#include "pf/runtime/runtime.hpp"
#include "portus/url.hpp"

namespace pf::net {

namespace {

using OriginMap = std::vector<std::pair<std::string, std::string>>;

OriginMap parse_origin_map(const std::string& text) {
	OriginMap out;
	std::string_view rest = text;
	while (!rest.empty()) {
		const auto comma = rest.find(',');
		const std::string entry(rest.substr(0, comma));
		rest = comma == std::string_view::npos ? std::string_view() : rest.substr(comma + 1);
		const auto equals = entry.find('=');
		portus::Url from, to;
		if (equals == std::string::npos || !portus::parse_url(entry.substr(0, equals), from) || !portus::parse_url(entry.substr(equals + 1), to)
			|| from.origin() != entry.substr(0, equals) || to.origin() != entry.substr(equals + 1) || to.scheme != "http" || to.host != "127.0.0.1") {
			throw std::invalid_argument("PRAEFORMA_TEST_ORIGIN_MAP must be \"<origin>=http://127.0.0.1:<port>,...\"");
		}
		out.emplace_back(from.origin(), to.origin());
	}
	return out;
}

const OriginMap& origin_map() {
	static const OriginMap map = parse_origin_map(process_env("PRAEFORMA_TEST_ORIGIN_MAP").value_or(""));
	return map;
}

std::string mapped(const std::string& url) {
	portus::Url parsed;
	if (origin_map().empty() || !portus::parse_url(url, parsed)) return url;
	for (const auto& [from, to] : origin_map())
		if (parsed.origin() == from) return to + parsed.target;
	return url;
}

constexpr int max_redirects = 20;	//Fetch の仕様の上限

[[noreturn]] void fail() { throw OutboundError(OutboundError::Kind::failed, "TypeError: fetch failed"); }

[[noreturn]] void time_out(Deadline deadline) {
	throw OutboundError(OutboundError::Kind::timed_out, deadline == Deadline::abort_signal
		? "TimeoutError: The operation was aborted due to timeout" : "AbortError: This operation was aborted");
}

bool is_redirect(int status) { return status == 301 || status == 302 || status == 303 || status == 307 || status == 308; }

//Location を今の URL から解く。http(s) 以外・読めないものは空
std::string resolve_location(const portus::Url& base, std::string location) {
	location = location.substr(0, location.find('#'));
	std::string next;
	portus::Url parsed;
	const auto scheme_end = location.find("://");
	if (scheme_end != std::string::npos && location.find_first_of("/?") > scheme_end) next = location;
	else if (location.starts_with("//")) next = base.scheme + ":" + location;
	else if (location.starts_with("/")) next = base.origin() + location;
	else {
		const std::string path = base.target.substr(0, base.target.find('?'));
		if (location.empty()) next = base.origin() + base.target;
		else if (location.starts_with("?")) next = base.origin() + path + location;
		else next = base.origin() + path.substr(0, path.rfind('/') + 1) + location;
	}
	if (!portus::parse_url(next, parsed) || (parsed.scheme != "http" && parsed.scheme != "https") || !parsed.userinfo.empty()) return "";
	//"." と ".." を解く (new URL(location, base) と同じ)
	const auto query = parsed.target.find('?');
	return parsed.origin() + http::url_normalize_path(parsed.target.substr(0, query)) + (query == std::string::npos ? "" : parsed.target.substr(query));
}

}

portus::FetchResponse request(const std::string& url, const Request& input) {
	const auto started = std::chrono::steady_clock::now();
	const auto left = [&] {
		const auto used = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
		return static_cast<long long>(input.timeout_ms) - used;
	};
	portus::FetchRequest req;
	req.method = input.method;
	req.headers = input.headers;
	//fetch の既定。accept-encoding は付けない (圧縮された本文を解かないため)
	for (const auto& [name, value] : { std::pair("accept", "*/*"), std::pair("accept-language", "*"), std::pair("sec-fetch-mode", "cors"), std::pair("user-agent", "node") }) {
		if (std::none_of(req.headers.begin(), req.headers.end(), [&](const auto& h) { return lapilli::text::ascii_lower(h.first) == name; }))
			req.headers.emplace_back(name, value);
	}
	req.body = input.body;
	req.max_response_bytes = input.max_response_bytes;
	req.return_redirects = true;	//3xx の扱いはここで決める
	req.ignore_body = input.ignore_body;
	req.cancel = input.cancel ? input.cancel : stop_flag();
	std::string target = url;
	for (int hops = 0;; ++hops) {
		const long long remaining = left();
		if (remaining <= 0) time_out(input.deadline);
		req.timeout_ms = static_cast<int>(remaining);
		portus::FetchResponse res;
		try {
			res = portus::fetch(mapped(target), req);
		} catch (const portus::FetchCancelled&) {
			throw OutboundError(OutboundError::Kind::cancelled, "AbortError: This operation was aborted");
		} catch (const std::exception& e) {
			//Portus は期限切れを FetchError("timeout") で知らせる
			if (left() <= 0 || std::string_view(e.what()) == "timeout") time_out(input.deadline);
			fail();
		}
		if (!is_redirect(res.status) || input.redirect == Redirect::manual) return res;
		if (input.redirect == Redirect::error) fail();
		const std::string* location = res.headers.find("location");
		if (!location) return res;
		portus::Url base, next_url;
		if (hops >= max_redirects || !portus::parse_url(target, base)) fail();
		const std::string next = resolve_location(base, *location);
		if (next.empty() || !portus::parse_url(next, next_url)) fail();
		//301・302 の POST と 303 は GET にして本文を捨てる
		const bool to_get = ((res.status == 301 || res.status == 302) && req.method == "POST")
			|| (res.status == 303 && req.method != "GET" && req.method != "HEAD");
		if (to_get) {
			req.method = "GET";
			req.body.clear();
		}
		const bool cross_origin = base.origin() != next_url.origin();
		portus::HeaderList kept;
		for (auto& [name, value] : req.headers) {
			const std::string lower = lapilli::text::ascii_lower(name);
			if (to_get && lower.starts_with("content-")) continue;
			//別の origin へ資格情報を持ち出さない (Node の fetch と同じ)
			if (cross_origin && (lower == "authorization" || lower == "cookie" || lower == "proxy-authorization" || lower == "host")) continue;
			kept.emplace_back(std::move(name), std::move(value));
		}
		req.headers = std::move(kept);
		target = next;
	}
}

void validate_test_origin_map() { origin_map(); }

std::string encode_uri_component(std::string_view text) {
	static constexpr char hex[] = "0123456789ABCDEF";
	std::string out;
	for (const unsigned char c : text) {
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
			|| std::string_view("-_.!~*'()").find(static_cast<char>(c)) != std::string_view::npos) {
			out += static_cast<char>(c);
		} else {
			out += '%';
			out += hex[c >> 4];
			out += hex[c & 15];
		}
	}
	return out;
}

std::string trim_trailing_slashes(std::string url) {
	while (!url.empty() && url.back() == '/') url.pop_back();
	return url;
}

}
