// Domain: declared-frontend
#include "pf/areas/a13_frontend/site.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <string_view>
#include <vector>

#include "pf/areas/a13_frontend/operations.hpp"
#include "pf/http/responses.hpp"

namespace pf::frontend {

namespace fs = std::filesystem;

namespace {

struct Asset {
	std::string_view name;
	const char* type;
};
//配るファイルはこれだけ。フォルダの中身を名前で引かせない
constexpr std::array<Asset, 11> kAssets = { {
	{ "index.html", "text/html; charset=utf-8" },
	{ "preview.html", "text/html; charset=utf-8" },
	{ "screen.css", "text/css; charset=utf-8" },
	{ "pf.css", "text/css; charset=utf-8" },
	{ "declaration.js", "text/javascript; charset=utf-8" },
	{ "screen.js", "text/javascript; charset=utf-8" },
	{ "front.js", "text/javascript; charset=utf-8" },
	{ "draws.js", "text/javascript; charset=utf-8" },
	{ "samples.js", "text/javascript; charset=utf-8" },
	{ "preview.js", "text/javascript; charset=utf-8" },
	{ "page.js", "text/javascript; charset=utf-8" },
} };

//本体は /ui の中からだけ読む。見本を描く枠 (preview.html) は、どこへも通信しない
constexpr const char* kPageCsp = "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; frame-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'";
constexpr const char* kPreviewCsp = "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; base-uri 'none'; form-action 'none'; frame-ancestors 'self'";

std::string read_file(const fs::path& path) {
	std::ifstream in(path, std::ios::binary);
	if (!in) throw std::runtime_error("cannot read " + path.filename().string());
	std::ostringstream out;
	out << in.rdbuf();
	return out.str();
}

}

lapilli::Json declarations(const fs::path& ui) {
	std::vector<fs::path> files;
	for (const auto& entry : fs::directory_iterator(ui / "screens")) if (entry.path().extension() == ".json") files.push_back(entry.path());
	std::ranges::sort(files);
	lapilli::Json out = lapilli::Json::array();
	for (const fs::path& file : files) out.push_back(lapilli::Json::parse(read_file(file)));
	return out;
}

portus::Reply serve_ui(const fs::path& ui, const std::string& name) {
	if (name == "declarations.json") return http::hono_json(portus::Json::parse(lapilli::json::stringify(declarations(ui))));
	if (name == "operations.json") return http::hono_json(portus::Json::parse(lapilli::json::stringify(operations_document())));
	const auto asset = std::ranges::find(kAssets, name.empty() ? std::string_view("index.html") : std::string_view(name), &Asset::name);
	if (asset == kAssets.end()) return http::hono_text("404 Not Found", 404);
	portus::Reply reply(200, read_file(ui / "web" / asset->name));
	reply.headers.emplace_back("Content-Type", asset->type);
	reply.headers.emplace_back("X-Content-Type-Options", "nosniff");
	if (asset->name.ends_with(".html")) {
		reply.headers.emplace_back("Content-Security-Policy", asset->name == "preview.html" ? kPreviewCsp : kPageCsp);
		reply.headers.emplace_back("Referrer-Policy", "no-referrer");
	}
	return reply;
}

}
