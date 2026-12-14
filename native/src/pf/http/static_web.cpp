#include "pf/http/static_web.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <system_error>

#include "pf/http/responses.hpp"

namespace pf::http {

namespace fs = std::filesystem;

namespace {

//index.ts の CT 表。無い拡張子は application/octet-stream
std::string content_type_for(const std::string& rel) {
	static const std::map<std::string, std::string> types = {
		{ ".html", "text/html; charset=utf-8" },
		{ ".js", "text/javascript; charset=utf-8" },
		{ ".css", "text/css; charset=utf-8" },
		{ ".json", "application/json; charset=utf-8" },
		{ ".svg", "image/svg+xml" },
		{ ".png", "image/png" },
		{ ".ico", "image/x-icon" },
		{ ".woff2", "font/woff2" },
	};
	//rel.slice(rel.lastIndexOf('.')) と同じ (ドットが無ければ最後の 1 文字になり、表に当たらない)
	const std::size_t dot = rel.rfind('.');
	const std::string ext = dot == std::string::npos ? rel.substr(rel.empty() ? 0 : rel.size() - 1) : rel.substr(dot);
	const auto it = types.find(ext);
	return it == types.end() ? "application/octet-stream" : it->second;
}

bool ascii_iequals(std::string_view a, std::string_view b) {
	if (a.size() != b.size()) return false;
	for (std::size_t i = 0; i < a.size(); ++i) {
		char x = a[i], y = b[i];
		if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
		if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
		if (x != y) return false;
	}
	return true;
}

bool is_single_dot(std::string_view s) { return s == "." || ascii_iequals(s, "%2e"); }
bool is_double_dot(std::string_view s) {
	return s == ".." || ascii_iequals(s, ".%2e") || ascii_iequals(s, "%2e.") || ascii_iequals(s, "%2e%2e");
}

}

std::string url_normalize_path(std::string_view raw) {
	std::vector<std::string> out;
	bool trailing = false;
	std::size_t i = raw.empty() || raw.front() == '/' || raw.front() == '\\' ? 1 : 0;
	while (true) {
		std::size_t end = i;
		while (end < raw.size() && raw[end] != '/' && raw[end] != '\\') ++end;
		const std::string_view seg = raw.substr(std::min(i, raw.size()), end - std::min(i, raw.size()));
		const bool last = end >= raw.size();
		if (is_double_dot(seg)) {
			if (!out.empty()) out.pop_back();
			trailing = last;
		} else if (is_single_dot(seg)) {
			trailing = last;
		} else {
			out.emplace_back(seg);
			trailing = false;
		}
		if (last) break;
		i = end + 1;
	}
	std::string path;
	for (const auto& seg : out) path += "/" + seg;
	if (trailing || path.empty()) path += "/";
	return path;
}

namespace {

std::optional<std::string> read_regular_file(const fs::path& file) {
	std::error_code ec;
	if (!fs::is_regular_file(file, ec)) return std::nullopt;
	const auto size = fs::file_size(file, ec);
	if (ec || size > max_static_file_bytes) return std::nullopt;
	std::ifstream in(file, std::ios::binary);
	if (!in) return std::nullopt;
	std::ostringstream out;
	out << in.rdbuf();
	return out.str();
}

}

portus::Reply serve_web(const fs::path& web_dist_in, const std::string& path) {
	const fs::path web_dist = web_dist_in.lexically_normal();
	//Node 版は new URL() で解いたパスを見る (".."・"%2e"・"\\" をパスの段として解く)。同じ形にしてから引く
	const std::string normalized = url_normalize_path(path);
	const std::string rel = normalized == "/" ? "/index.html" : normalized;
	//join(webDist, rel) の正規化で webDist の外へ出るものは 403 (index.ts の startsWith 検査)
	const fs::path joined = (web_dist / fs::path(rel).relative_path()).lexically_normal();
	const auto [root_end, joined_it] = std::mismatch(web_dist.begin(), web_dist.end(), joined.begin(), joined.end());
	if (root_end != web_dist.end()) return hono_text("forbidden", 403);

	if (auto body = read_regular_file(joined)) {
		return portus::Reply(200, std::move(*body), { { "content-type", content_type_for(rel) } });
	}
	//SPA ルート (/projects/.. など) は index.html を返す
	if (auto index = read_regular_file(web_dist / "index.html")) return hono_html(std::move(*index));
	return hono_text("web/dist 未ビルド — `npm run build:web` を実行してください", 503);
}

std::vector<portus::RouteDef> web_routes(const fs::path& web_dist, std::size_t max_depth) {
	std::vector<portus::RouteDef> routes;
	const auto handler = [web_dist](portus::RequestContext& ctx) -> portus::Reply { return serve_web(web_dist, ctx.path); };
	routes.emplace_back("GET", "/", handler);
	std::string pattern;
	for (std::size_t depth = 1; depth <= max_depth; ++depth) {
		pattern += "/{s" + std::to_string(depth) + "}";
		routes.emplace_back("GET", pattern, handler);
	}
	return routes;
}

}
