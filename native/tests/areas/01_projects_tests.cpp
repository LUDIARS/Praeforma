// Domain: project-access
//projects / members の書き込みのうち、突き合わせ (tests/parity/suites/01-*.mjs) で見にくい所: DB が無いときの順番と anatomia_repo の形
#include <fstream>
#include <memory>
#include <sstream>

#include "check.hpp"
#include "lapilli/json.hpp"
#include "pf/areas/a01_auth_projects/paseto.hpp"
#include "pf/areas/a01_auth_projects/projects.hpp"
#include "pf/http/app.hpp"
#include "portus/event_loop.hpp"
#include "portus/net.hpp"

using namespace pf;

namespace {

//"good" だけを通す検証器
class OneToken : public auth::TokenVerifier {
public:
	std::optional<auth::Identity> verify(const std::string& token) override {
		if (token != "good") return std::nullopt;
		return auth::Identity{ "u1", "general", std::nullopt, std::nullopt };
	}
};

//DB に繋がっていないサーバ
struct Server {
	http::AppContext app;
	portus::LoopThread loop;
	std::unique_ptr<portus::HttpServer> server;
	int port = 0;

	explicit Server(bool local) {
		app.config.local_mode = local;
		app.config.port = 0;
		app.config.public_url = "https://pf.test";
		app.db = http::DbState{ false, "connection refused" };
		if (!local) app.token_verifier = std::make_shared<OneToken>();
		server = std::make_unique<portus::HttpServer>(loop.loop(), http::make_server_options(app));
		port = server->listen(0);
	}
	~Server() { server->close(); }

	portus::FetchResponse send(const std::string& method, const std::string& path, const std::string& authorization = "") const {
		portus::FetchRequest req;
		req.method = method;
		req.timeout_ms = 60000;	//時間は確かめない。CI の PC が数秒止まっても、時間切れで落とさない
		req.body = "{}";
		req.headers.emplace_back("origin", "https://pf.test");
		if (!authorization.empty()) req.headers.emplace_back("authorization", authorization);
		return portus::fetch("http://127.0.0.1:" + std::to_string(port) + path, req);
	}
};

const std::vector<std::pair<std::string, std::string>> kWrites = {
	{ "POST", "/api/projects" }, { "PATCH", "/api/projects/p1" }, { "DELETE", "/api/projects/p1" },
	{ "POST", "/api/projects/p1/members" }, { "PATCH", "/api/projects/p1/members/m1" }, { "DELETE", "/api/projects/p1/members/m1" },
};

}

TEST_CASE("anatomia_repo: Node の正規表現と同じものを通す") {
	std::ifstream in(std::string(PF_TEST_FIXTURES) + "/01-projects.json", std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	const auto data = lapilli::Json::parse(text.str());
	std::size_t accepted = 0;
	for (const auto& c : data.at("anatomia_repo")) {
		const std::string sample = c.at("text").get<std::string>();
		const bool ok = areas::a01::is_anatomia_repo(sample);
		if (ok != c.at("ok").get<bool>()) std::fprintf(stderr, "anatomia_repo: \"%s\"\n", sample.c_str());
		CHECK_EQ(ok, c.at("ok").get<bool>());
		accepted += ok;
	}
	CHECK(accepted > 0 && accepted < data.at("anatomia_repo").size());
}

TEST_CASE("書き込み: 個人用モードで DB が無ければ、本文を見る前に 500 db_unavailable") {
	Server s(true);
	for (const auto& [method, path] : kWrites) {
		const auto res = s.send(method, path);
		CHECK_EQ(res.status, 500);
		CHECK_EQ(res.body, std::string(R"({"error":"db_unavailable"})"));
	}
}

TEST_CASE("書き込み: 複数人モードでは DB より先に認証を見る") {
	Server s(false);
	for (const auto& [method, path] : kWrites) {
		const auto missing = s.send(method, path);
		CHECK_EQ(missing.status, 401);
		CHECK_EQ(missing.body, std::string(R"({"error":"unauthorized"})"));
		const auto invalid = s.send(method, path, "Bearer bad");
		CHECK_EQ(invalid.status, 401);
		CHECK_EQ(invalid.body, std::string(R"({"error":"invalid_token"})"));
		const auto valid = s.send(method, path, "bEaReR   good ");
		CHECK_EQ(valid.status, 500);
		CHECK_EQ(valid.body, std::string(R"({"error":"db_unavailable"})"));
	}
}

TEST_CASE("Cernere に繋がらないとき: 起動は続け、どの token も通さない") {
	portus::LoopThread loop;
	Runtime runtime(loop.loop());
	AppConfig config;
	config.public_url = "https://pf.test";
	//127.0.0.1 の 1 番には誰もいない (接続を断られる)
	const auto verifier = auth::make_cernere_verifier(config, runtime,
		[](const std::string& name) { return name == "CERNERE_BASE_URL" ? std::optional<std::string>("http://127.0.0.1:1") : std::nullopt; });
	CHECK(!verifier->verify("v4.public.AAAA"));
	runtime.stop();
	CHECK(!verifier->verify("v4.public.AAAA"));
}

PF_TEST_MAIN()
