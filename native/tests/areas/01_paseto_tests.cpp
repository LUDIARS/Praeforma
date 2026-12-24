// Domain: project-access
//Cernere の token の検証: npm paseto で作った token (tests/fixtures/paseto.json。鍵は使い捨て) を、代役の鍵配布から検証する
#include <atomic>
#include <fstream>
#include <sstream>
#include <thread>

#include "check.hpp"
#include "pf/areas/a01_auth_projects/paseto.hpp"
#include "portus/event_loop.hpp"
#include "portus/http.hpp"

using namespace pf;
using namespace std::chrono_literals;

namespace {

portus::Json fixture() {
	std::ifstream in(std::string(PF_TEST_FIXTURES) + "/paseto.json", std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	return portus::Json::parse(text.str());
}

}

TEST_CASE("paseto: 鍵を取り、正しい token だけを利用者にする") {
	const auto data = fixture();
	const auto token = [&](const char* name) { return data.at("tokens").at(name).as_string(); };
	portus::LoopThread loop;
	std::atomic<int> requests{ 0 };
	portus::HttpServerOptions options;
	options.routes.emplace_back("GET", "/.well-known/cernere-public-key", [&](portus::RequestContext&) {
		++requests;
		return portus::Reply(portus::Json::object({ { "keys", portus::Json::array({
			portus::Json::object({ { "kid", "short" }, { "public_key", "AAAA" } }),
			portus::Json::object({ { "kid", "k1" }, { "public_key", data.at("public_key").as_string() } }) }) } }));
	});
	portus::HttpServer cernere(loop.loop(), std::move(options));
	const std::string base = "http://127.0.0.1:" + std::to_string(cernere.listen(0));
	{
		Runtime runtime(loop.loop());
		AppConfig config;
		config.public_url = "https://pf.test";
		const auto verifier = auth::make_cernere_verifier(config, runtime,
			[&](const std::string& name) { return name == "CERNERE_BASE_URL" ? std::optional(base) : std::nullopt; });
		std::optional<auth::Identity> id;
		for (int i = 0; i < 200 && !(id = verifier->verify(token("ok"))); ++i) std::this_thread::sleep_for(10ms);
		CHECK(id.has_value());
		if (id) {
			CHECK_EQ(id->user_id, std::string("u1"));
			CHECK_EQ(id->role, std::string("admin"));
			CHECK_EQ(id->display_name.value_or("-"), std::string("山田"));
			CHECK_EQ(id->project_key.value_or("-"), std::string("praeforma"));
		}
		const auto minimal = verifier->verify(token("minimal"));
		CHECK(minimal && minimal->role == "general" && !minimal->display_name && !minimal->project_key);
		for (const char* bad : { "kind", "audience", "expired", "nosub" }) CHECK(!verifier->verify(token(bad)));
		std::string tampered = token("ok");
		tampered[40] = tampered[40] == 'A' ? 'B' : 'A';
		CHECK(!verifier->verify(tampered));
		CHECK(!verifier->verify("v4.local.x"));
		CHECK_EQ(requests.load(), 1);
		runtime.stop();
	}
	cernere.close();
}

PF_TEST_MAIN()
