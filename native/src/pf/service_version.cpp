// Domain: native-server
#include "pf/service_version.hpp"

#include <fstream>
#include <sstream>

#include "portus/json.hpp"

namespace pf {

namespace {

std::string trim(const std::string& s) {
	const auto ws = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
	std::size_t b = 0, e = s.size();
	while (b < e && ws(s[b])) ++b;
	while (e > b && ws(s[e - 1])) --e;
	return s.substr(b, e - b);
}

std::optional<std::string> from_manifest(const std::filesystem::path& file) {
	std::error_code ec;
	const auto size = std::filesystem::file_size(file, ec);
	//package.json は小さい。上限を超えるものは読まない
	if (ec || size > 1024 * 1024) return std::nullopt;
	std::ifstream in(file, std::ios::binary);
	if (!in) return std::nullopt;
	std::ostringstream text;
	text << in.rdbuf();
	try {
		const portus::Json doc = portus::Json::parse(text.str());
		const std::string version = trim(doc.at("version").as_string());
		if (!version.empty()) return version;
	} catch (const portus::JsonError&) {
	}
	return std::nullopt;
}

}

std::string resolve_service_version(const EnvLookup& env, const std::optional<std::filesystem::path>& repo_root) {
	for (const char* key : { "EXCUBITOR_SERVICE_VERSION", "PRAEFORMA_SERVICE_VERSION", "npm_package_version" }) {
		if (const auto value = env(key)) {
			const std::string v = trim(*value);
			if (!v.empty()) return v;
		}
	}
	//Node 版は dist の位置から server/package.json を読む。native も同じファイルを版の正とする
	if (repo_root) {
		if (auto v = from_manifest(*repo_root / "server" / "package.json")) return *v;
	}
	return unknown_version;
}

}
