//HTTP の黒箱テスト: 一時ディレクトリの web/dist と SQLite で個人用モードのサーバを立て、実際に要求を送る
#include <filesystem>
#include <fstream>

#include "check.hpp"
#include "lapilli/sqlite.hpp"
#include "pf/http/app.hpp"
#include "pf/http/static_web.hpp"
#include "portus/event_loop.hpp"
#include "portus/net.hpp"

using namespace pf;
namespace fs = std::filesystem;

namespace {

struct Fixture {
	fs::path root;
	fs::path db_path;
	portus::LoopThread loop_thread;
	std::unique_ptr<portus::HttpServer> server;
	int port = 0;

	explicit Fixture(bool with_dist = true, bool with_db = true) {
		root = fs::temp_directory_path() / ("pf-native-app-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
		fs::remove_all(root);
		fs::create_directories(root / "server");
		fs::create_directories(root / "web");
		std::ofstream(root / "server" / "package.json") << R"({"version":"0.1.0"})";
		if (with_dist) {
			fs::create_directories(root / "web" / "dist" / "assets");
			std::ofstream(root / "web" / "dist" / "index.html") << "<!doctype html><title>pf</title>";
			std::ofstream(root / "web" / "dist" / "assets" / "app.js") << "console.log(1)";
			std::ofstream(root / "web" / "dist" / "assets" / "font.bin") << "x";
		}
		std::ofstream(root / "secret.txt") << "outside";
		db_path = root / "praeforma.sqlite";
		if (with_db) {
			lapilli::sqlite::OpenOptions options;
			options.create = true;
			auto db = lapilli::sqlite::Database::open(db_path.string(), options);
			db.exec("CREATE TABLE t (x INTEGER)");
		}

		http::AppContext app;
		app.config.local_mode = true;
		app.config.local_storage = "sqlite";
		app.config.port = 0;
		app.config.public_url = "https://pf.test";
		app.config.local_db_path = db_path.string();
		app.db = probe_local_sqlite(app.config.local_db_path);
		app.version = "0.1.0";
		app.repo_root = root;
		server = std::make_unique<portus::HttpServer>(loop_thread.loop(), http::make_server_options(app));
		port = server->listen(0);
	}
	~Fixture() {
		server->close();
		fs::remove_all(root);
	}

	portus::FetchResponse request(const std::string& method, const std::string& path, portus::HeaderList headers = {}) const {
		portus::FetchRequest req;
		req.method = method;
		req.headers = std::move(headers);
		req.timeout_ms = 5000;
		if (method == "POST") req.body = "{}";
		return portus::fetch("http://127.0.0.1:" + std::to_string(port) + path, req);
	}
};

}

TEST_CASE("health: Node 版と同じ形 (キー順まで) で、DB が開ければ db: sqlite") {
	Fixture f;
	const auto res = f.request("GET", "/api/health");
	CHECK_EQ(res.status, 200);
	CHECK_EQ(res.headers.get("content-type"), std::string("application/json"));
	CHECK_EQ(res.body, std::string(R"({"ok":true,"service":"praeforma","version":"0.1.0","port":0,"db":"sqlite","storage":"sqlite","db_error":null,"localMode":true})"));
	CHECK_EQ(res.headers.get("cache-control"), std::string("no-store, max-age=0"));
	CHECK_EQ(res.headers.get("pragma"), std::string("no-cache"));
	CHECK_EQ(res.headers.get("expires"), std::string("0"));
	CHECK_EQ(res.headers.get("vary"), std::string("Origin"));
	CHECK(!res.headers.find("access-control-allow-origin"));
}

TEST_CASE("health: DB ファイルが無くても 200 で db: down を返す (空の DB を作らない)") {
	Fixture f(true, false);
	const auto res = f.request("GET", "/api/health");
	CHECK_EQ(res.status, 200);
	const auto body = portus::Json::parse(res.body);
	CHECK_EQ(body.at("db").as_string(), std::string("down"));
	CHECK(body.at("db_error").is_string());
	CHECK(!fs::exists(f.db_path));
}

TEST_CASE("origin: 許可した Origin には ACAO を返し、許可外は 403 local_origin_rejected") {
	Fixture f;
	const auto ok = f.request("GET", "/api/health", { { "origin", "https://pf.test" } });
	CHECK_EQ(ok.status, 200);
	CHECK_EQ(ok.headers.get("access-control-allow-origin"), std::string("https://pf.test"));
	const auto ng = f.request("GET", "/api/health", { { "origin", "https://evil.test" } });
	CHECK_EQ(ng.status, 403);
	CHECK_EQ(ng.body, std::string(R"({"error":"local_origin_rejected"})"));
	CHECK_EQ(ng.headers.get("cache-control"), std::string("no-store, max-age=0"));
	CHECK(!ng.headers.find("vary"));
}

TEST_CASE("static: web/dist の配信・SPA フォールバック・外へ出るパスの拒否") {
	Fixture f;
	const auto index = f.request("GET", "/");
	CHECK_EQ(index.status, 200);
	CHECK_EQ(index.headers.get("content-type"), std::string("text/html; charset=utf-8"));
	CHECK_EQ(index.body, std::string("<!doctype html><title>pf</title>"));
	const auto js = f.request("GET", "/assets/app.js");
	CHECK_EQ(js.headers.get("content-type"), std::string("text/javascript; charset=utf-8"));
	CHECK_EQ(js.body, std::string("console.log(1)"));
	CHECK_EQ(f.request("GET", "/assets/font.bin").headers.get("content-type"), std::string("application/octet-stream"));
	const auto spa = f.request("GET", "/projects/abc/specs");
	CHECK_EQ(spa.status, 200);
	CHECK_EQ(spa.headers.get("content-type"), std::string("text/html; charset=UTF-8"));
	CHECK_EQ(spa.body, index.body);
	CHECK_EQ(f.request("GET", "/assets").body, index.body);	//ディレクトリはファイルとして返さない
	//".." は URL として解いてから引くので web/dist の外へは出ず、無いファイルとして index.html になる (Node 版と同じ)
	const auto escape = f.request("GET", "/assets/../../secret.txt");
	CHECK_EQ(escape.status, 200);
	CHECK_EQ(escape.body, index.body);
	CHECK_EQ(f.request("GET", "/%2e%2e/secret.txt").body, index.body);
	CHECK_EQ(f.request("GET", "/x/%2E%2E/assets/app.js").body, std::string("console.log(1)"));
}

TEST_CASE("static: パスの正規化は new URL(...).pathname と同じ") {
	const std::pair<const char*, const char*> cases[] = {
		{ "/", "/" }, { "/a/..", "/" }, { "/a/.", "/a/" }, { "/a//b", "/a//b" }, { "/a/b/", "/a/b/" },
		{ "/assets/../../server/package.json", "/server/package.json" }, { "/%2e%2e/x", "/x" }, { "/%2E./x", "/x" },
		{ "/.%2e/x", "/x" }, { "/a\\..\\b", "/b" }, { "/a/%2e/b", "/a/b" }, { "/..", "/" }, { "/../..", "/" },
		{ "/x/..%2f/y", "/x/..%2f/y" }, { "/a/.../b", "/a/.../b" },
	};
	for (const auto& [raw, expected] : cases) CHECK_EQ(http::url_normalize_path(raw), std::string(expected));
}

TEST_CASE("static: web/dist が無ければ 503 で build を促す") {
	Fixture f(false, true);
	const auto res = f.request("GET", "/projects");
	CHECK_EQ(res.status, 503);
	CHECK_EQ(res.headers.get("content-type"), std::string("text/plain; charset=UTF-8"));
}

TEST_CASE("origin: 移していない状態変更は Origin 無しなら route より先に 404 (段0の既知の差。Node は 403)") {
	Fixture f;
	CHECK_EQ(f.request("POST", "/api/projects").status, 404);
}

PF_TEST_MAIN()
