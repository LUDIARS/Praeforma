// Domain: native-server
#include <filesystem>
#include <fstream>
#include <map>

#include "check.hpp"
#include "lapilli/fs.hpp"
#include "pf/repo_root.hpp"
#include "pf/service_version.hpp"

using namespace pf;
namespace fs = std::filesystem;

static EnvLookup env_of(std::map<std::string, std::string> values) {
	return [values](const std::string& name) -> std::optional<std::string> {
		const auto it = values.find(name);
		if (it == values.end()) return std::nullopt;
		return it->second;
	};
}

static fs::path make_repo(const std::string& name, const std::string& package_json) {
	const fs::path root = fs::temp_directory_path() / ("pf-native-" + name);
	fs::remove_all(root);
	fs::create_directories(root / "server");
	fs::create_directories(root / "web");
	std::ofstream(root / "server" / "package.json") << package_json;
	return root;
}

TEST_CASE("version: 注入された版を最優先で採る (空白だけの値は飛ばす)") {
	const fs::path root = make_repo("ver1", R"({"version":"0.1.0"})");
	CHECK_EQ(resolve_service_version(env_of({ { "EXCUBITOR_SERVICE_VERSION", " 2.3.4 " } }), root), std::string("2.3.4"));
	CHECK_EQ(resolve_service_version(env_of({ { "EXCUBITOR_SERVICE_VERSION", "  " }, { "PRAEFORMA_SERVICE_VERSION", "5.0.0" } }), root),
		std::string("5.0.0"));
	CHECK_EQ(resolve_service_version(env_of({ { "npm_package_version", "9.9.9" } }), root), std::string("9.9.9"));
	fs::remove_all(root);
}

TEST_CASE("version: 注入が無ければ server/package.json、読めなければ 0.0.0+unversioned") {
	const fs::path root = make_repo("ver2", R"({"name":"praeforma-server","version":"0.1.0"})");
	CHECK_EQ(resolve_service_version(env_of({}), root), std::string("0.1.0"));
	std::ofstream(root / "server" / "package.json") << "not json";
	CHECK_EQ(resolve_service_version(env_of({}), root), std::string(unknown_version));
	CHECK_EQ(resolve_service_version(env_of({}), std::nullopt), std::string(unknown_version));
	fs::remove_all(root);
}

TEST_CASE("repo root: PRAEFORMA_REPO_ROOT は目印 (server/package.json と web/) がある時だけ使う") {
	const fs::path root = make_repo("root1", "{}");
	CHECK(resolve_repo_root(env_of({ { "PRAEFORMA_REPO_ROOT", root.string() } })) == root);
	//環境変数は UTF-8。Windows の既定の文字コードで読むと日本語のフォルダが見つからない
	const fs::path japanese = root / u8"試験 空間";
	fs::create_directories(japanese / "web");
	fs::create_directories(japanese / "server");
	std::ofstream(japanese / "server" / "package.json") << "{}";
	CHECK(resolve_repo_root(env_of({ { "PRAEFORMA_REPO_ROOT", lapilli::fs::to_utf8(japanese) } })) == japanese);
	fs::remove_all(root / "web");
	CHECK(!resolve_repo_root(env_of({ { "PRAEFORMA_REPO_ROOT", root.string() } })).has_value());
	fs::remove_all(root);
}

PF_TEST_MAIN()
