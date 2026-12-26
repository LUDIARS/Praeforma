// Domain: native-server
//担当ごとの範囲が共通で使う部品: 要求の利用者・背景処理・外向きの HTTP・Anatomia の突合・材料の通知・404 と OPTIONS
#include <atomic>
#include <chrono>
#include <future>
#include <set>
#include <thread>

#include "check.hpp"
#include "pf/anatomia/client.hpp"
#include "pf/areas/areas.hpp"
#include "pf/auth/identity.hpp"
#include "pf/events/management.hpp"
#include "pf/events/material.hpp"
#include "pf/http/app.hpp"
#include "pf/http/app_error.hpp"
#include "pf/net/outbound.hpp"
#include "pf/runtime/runtime.hpp"
#include "portus/event_loop.hpp"
#include "portus/net.hpp"

using namespace pf;
using namespace std::chrono_literals;

namespace {

struct FakeVerifier : auth::TokenVerifier {
	std::optional<auth::Identity> verify(const std::string& token) override {
		if (token != "good") return std::nullopt;
		return auth::Identity{ "user-1", "general", std::nullopt, "praeforma" };
	}
};

int auth_status(const std::string* header, bool local = false) {
	try {
		auth::authenticate(header, std::make_shared<FakeVerifier>(), local);
		return 200;
	} catch (const http::AppError& e) {
		CHECK_EQ(e.error(), std::string(header && header->size() > 8 ? "invalid_token" : "unauthorized"));
		return e.status();
	}
}

//外向き HTTP の相手
struct Upstream {
	portus::LoopThread loop;
	std::unique_ptr<portus::HttpServer> server;
	std::string base;

	Upstream() {
		portus::HttpServerOptions options;
		const auto redirect = [](std::string to, int status = 302) {
			return [to, status](portus::RequestContext&) { return portus::Reply(status, "", { { "location", to } }); };
		};
		const auto echo = [](portus::RequestContext& ctx) {
			return portus::Reply(200, ctx.method + " " + ctx.path + " [" + ctx.body + "] " + ctx.headers.get("authorization", "-"));
		};
		options.routes.emplace_back("GET", "/a/redirect", redirect("../echo"));
		options.routes.emplace_back("GET", "/loop", redirect("/loop"));
		options.routes.emplace_back("POST", "/post302", redirect("/echo"));
		options.routes.emplace_back("POST", "/post307", redirect("/echo", 307));
		options.routes.emplace_back("GET", "/file", redirect("file:///etc/hostname"));
		options.routes.emplace_back("GET", "/a/{rest:*}", echo);
		options.routes.emplace_back("GET", "/echo", echo);
		options.routes.emplace_back("POST", "/echo", echo);
		options.routes.emplace_back("GET", "/accept", [](portus::RequestContext& ctx) { return portus::Reply(200, ctx.headers.get("accept", "-")); });
		options.routes.emplace_back("GET", "/slow", [](portus::RequestContext&) {
			std::this_thread::sleep_for(400ms);
			return portus::Reply("late");
		});
		server = std::make_unique<portus::HttpServer>(loop.loop(), std::move(options));
		base = "http://127.0.0.1:" + std::to_string(server->listen(0));
	}
	~Upstream() { server->close(); }
};

std::string outbound_failure(const std::string& url, net::Request request = {}) {
	try {
		net::request(url, request);
		return "";
	} catch (const net::OutboundError& e) {
		return e.what();
	}
}

struct Site {
	http::AppContext app;
	portus::LoopThread loop;
	std::unique_ptr<portus::HttpServer> server;
	std::string base;

	explicit Site(bool local) {
		app.config.local_mode = local;
		app.config.local_storage = "postgres";
		app.config.public_url = "https://pf.test";
		app.db = { false, "off" };
		app.version = "0";
		if (!local) app.token_verifier = std::make_shared<FakeVerifier>();
		server = std::make_unique<portus::HttpServer>(loop.loop(), http::make_server_options(app));
		base = "http://127.0.0.1:" + std::to_string(server->listen(0));
	}
	~Site() { server->close(); }
	portus::FetchResponse send(const std::string& method, const std::string& path, portus::HeaderList headers = {}) const {
		portus::FetchRequest req;
		req.method = method;
		req.headers = std::move(headers);
		req.timeout_ms = 60000;	//時間は確かめない。CI の PC が数秒止まっても、時間切れで落とさない
		return portus::fetch(base + path, req);
	}
};

}

TEST_CASE("identity: Bearer の読み方と 401 は requireAuth と同じ") {
	const std::string good = "Bearer good", lower = "bearer   good ", bad = "Bearer nope", empty = "Bearer  ", basic = "Basic x";
	CHECK_EQ(auth_status(&good), 200);
	CHECK_EQ(auth_status(&lower), 200);
	CHECK_EQ(auth_status(&bad), 401);
	CHECK_EQ(auth_status(&empty), 401);
	CHECK_EQ(auth_status(&basic), 401);
	CHECK_EQ(auth_status(nullptr), 401);
	CHECK_EQ(auth_status(nullptr, true), 200);	//個人用モードは見ない
}

TEST_CASE("identity: スコープの中だけ、張ったスレッドだけで見える") {
	bool threw = false;
	try { auth::current_identity(); } catch (const std::logic_error&) { threw = true; }
	CHECK(threw);
	auth::IdentityScope outer({ "a", "general", std::nullopt, std::nullopt });
	{
		auth::IdentityScope inner(auth::local_identity());
		CHECK_EQ(auth::current_identity().user_id, std::string("local-reviewer"));
	}
	CHECK_EQ(auth::current_identity().user_id, std::string("a"));
	const bool seen = std::async(std::launch::async, [] {
		try { auth::current_identity(); return true; } catch (const std::logic_error&) { return false; }
	}).get();
	CHECK(!seen);
}

TEST_CASE("runtime: 繰り返しは重ならず、停止は仕事の終わりを待つ") {
	portus::LoopThread loop;
	std::atomic<int> running{ 0 }, overlap{ 0 }, ticks{ 0 };
	std::string order;
	Runtime runtime(loop.loop());
	runtime.on_stop([&] { order += "1"; });
	runtime.on_stop([&] { order += "2"; });
	runtime.every("tick", 5ms, [&] {
		if (running.fetch_add(1)) ++overlap;
		std::this_thread::sleep_for(20ms);
		--running;
		if (++ticks == 1) throw std::runtime_error("one failure does not stop the timer");
	}, true);
	std::atomic<bool> fired{ false }, cancelled_fired{ false };
	runtime.after("once", 10ms, [&] { fired = true; });
	runtime.after("cancelled", 10ms, [&] { cancelled_fired = true; })();
	std::this_thread::sleep_for(200ms);
	std::atomic<bool> finished{ false };
	CHECK(runtime.submit("long", [&] { std::this_thread::sleep_for(50ms); finished = true; }));
	runtime.stop();
	CHECK(finished.load());
	CHECK(ticks.load() >= 3);
	CHECK_EQ(overlap.load(), 0);
	CHECK(fired.load());
	CHECK(!cancelled_fired.load());
	CHECK_EQ(order, std::string("21"));
	CHECK(!runtime.submit("after stop", [] {}));
	const int at_stop = ticks.load();
	std::this_thread::sleep_for(30ms);
	CHECK_EQ(ticks.load(), at_stop);
}

TEST_CASE("runtime: ループが動く前に頼んだタイマーも、動き出してから 1 回ずつ動く") {
	portus::EventLoop loop;
	Runtime runtime(loop);
	std::atomic<int> once{ 0 }, ticks{ 0 };
	std::vector<std::thread> callers;
	for (int i = 0; i < 8; ++i) callers.emplace_back([&] {
		for (int n = 0; n < 50; ++n) runtime.after("once", 1ms, [&] { ++once; });
	});
	runtime.every("tick", 5ms, [&] { ++ticks; });
	for (auto& caller : callers) caller.join();
	CHECK_EQ(once.load(), 0);
	std::thread runner([&] { loop.run(); });
	std::this_thread::sleep_for(300ms);
	loop.stop();
	runner.join();
	runtime.stop();
	CHECK_EQ(once.load(), 400);
	CHECK(ticks.load() >= 3);
}

TEST_CASE("runtime: 背景の待ち行列が満杯でも、時刻の来た仕事は後で動く") {
	portus::LoopThread loop;
	Runtime runtime(loop.loop(), 1);
	std::atomic<bool> release{ false }, fired{ false };
	while (runtime.submit("fill", [&] { while (!release) std::this_thread::sleep_for(1ms); })) {}
	runtime.after("late", 1ms, [&] { fired = true; });
	std::this_thread::sleep_for(50ms);
	release = true;
	for (int i = 0; i < 200 && !fired; ++i) std::this_thread::sleep_for(10ms);
	CHECK(fired.load());
	runtime.stop();
}

TEST_CASE("outbound: 転送の追い方と失敗の文言は Node の fetch と同じ") {
	Upstream up;
	net::Request with_token;
	with_token.headers = { { "authorization", "Bearer t" } };
	CHECK_EQ(net::request(up.base + "/a/redirect", with_token).body, std::string("GET /echo [] Bearer t"));
	net::Request post;
	post.method = "POST";
	post.body = "x";
	CHECK_EQ(net::request(up.base + "/post302", post).body, std::string("GET /echo [] -"));
	CHECK_EQ(net::request(up.base + "/post307", post).body, std::string("POST /echo [x] -"));
	const std::string failed = "TypeError: fetch failed";
	CHECK_EQ(outbound_failure(up.base + "/loop"), failed);
	CHECK_EQ(outbound_failure(up.base + "/file"), failed);
	net::Request request;
	request.redirect = net::Redirect::error;
	CHECK_EQ(outbound_failure(up.base + "/a/redirect", request), failed);
	request.redirect = net::Redirect::manual;
	CHECK_EQ(net::request(up.base + "/a/redirect", request).status, 302);
	request = {};
	request.timeout_ms = 50;
	CHECK_EQ(outbound_failure(up.base + "/slow", request), std::string("AbortError: This operation was aborted"));
	request.deadline = net::Deadline::abort_signal;
	CHECK_EQ(outbound_failure(up.base + "/slow", request), std::string("TimeoutError: The operation was aborted due to timeout"));
	CHECK_EQ(net::encode_uri_component("a/b c~'あ"), std::string("a%2Fb%20c~'%E3%81%82"));
}

TEST_CASE("outbound: 別の origin へ転送されるとき authorization を渡さない") {
	Upstream target;
	portus::LoopThread loop;
	portus::HttpServerOptions options;
	options.routes.emplace_back("GET", "/x", [&](portus::RequestContext&) { return portus::Reply(302, "", { { "location", target.base + "/echo" } }); });
	portus::HttpServer server(loop.loop(), std::move(options));
	const std::string base = "http://127.0.0.1:" + std::to_string(server.listen(0));
	net::Request request;
	request.headers = { { "Authorization", "Bearer secret" }, { "accept", "application/json" } };
	CHECK_EQ(net::request(base + "/x", request).body, std::string("GET /echo [] -"));
	server.close();
}

TEST_CASE("outbound: accept が無ければ fetch の既定を付ける") {
	Upstream up;
	net::Request request;
	CHECK_EQ(net::request(up.base + "/accept", request).body, std::string("*/*"));
	request.headers = { { "Accept", "text/plain" } };
	CHECK_EQ(net::request(up.base + "/accept", request).body, std::string("text/plain"));
}

TEST_CASE("outbound: 停止の印が立つと、応答を待つ要求を打ち切る") {
	Upstream up;
	std::thread stopper([] {
		std::this_thread::sleep_for(50ms);
		*stop_flag() = true;
	});
	const auto started = std::chrono::steady_clock::now();
	const std::string failure = outbound_failure(up.base + "/slow");
	const auto took = std::chrono::steady_clock::now() - started;
	stopper.join();
	*stop_flag() = false;
	CHECK_EQ(failure, std::string("AbortError: This operation was aborted"));
	CHECK(took < 300ms);
}

TEST_CASE("anatomia: matchDomain") {
	const std::vector<anatomia::Domain> catalog = { { "battle-core", std::nullopt, 1 }, { "Player", "Battle の 主役", 2 }, { "battle", std::nullopt, 0 } };
	CHECK_EQ(anatomia::match_domain(" PLAYER ", catalog).exact.value_or("-"), std::string("Player"));
	CHECK_EQ(anatomia::match_domain("Battle _ Core", catalog).exact.value_or("-"), std::string("battle-core"));
	const auto part = anatomia::match_domain("battl", catalog);
	CHECK(!part.exact);
	CHECK_EQ(part.candidates.size(), std::size_t{3});
	CHECK_EQ(part.candidates.at(0), std::string("battle"));
	CHECK_EQ(part.candidates.at(2), std::string("Player"));
	CHECK(anatomia::match_domain("  ", catalog).candidates.empty());
	CHECK(anatomia::is_valid_repo("LUDIARS/Praeforma"));
	for (const char* bad : { "", "/a", "a/", "a/b/c", "-a", "a b" }) CHECK(!anatomia::is_valid_repo(bad));
}

TEST_CASE("events: 材料が変わる 9 ルートだけを見分ける") {
	const std::string p = "/api/projects/{pid}";
	CHECK(events::is_material_route("POST", p + "/specs"));
	CHECK(events::is_material_route("PATCH", p + "/specs/{sid}"));
	CHECK(events::is_material_route("PUT", p + "/visuals/{vid}"));
	CHECK(events::is_material_route("PUT", p + "/ux-goal"));
	CHECK(!events::is_material_route("POST", p + "/visuals"));
	CHECK(!events::is_material_route("PUT", p + "/specs/{sid}/targets"));
	CHECK(!events::is_material_route("GET", p + "/specs"));
	CHECK(!events::is_material_route("POST", p + "/spec-fragments"));
	std::string seen;
	events::set_material_listener([&](const std::string& pid) { seen = pid; throw std::runtime_error("listener"); });
	events::notify_material_change("p1");
	events::set_material_listener({});
	CHECK_EQ(seen, std::string("p1"));
	CHECK(!events::management_enabled());
	events::publish_management_change({ "spec", "updated", "p", "t", "c", std::nullopt });
}

TEST_CASE("http: 表に無いパスと OPTIONS は Hono と同じ") {
	Site site(true);
	const portus::HeaderList self{ { "origin", "https://pf.test" } };
	const auto unknown = site.send("POST", "/api/projects/x/nope", self);
	CHECK_EQ(unknown.status, 404);
	CHECK_EQ(unknown.body, std::string("404 Not Found"));
	CHECK_EQ(unknown.headers.get("access-control-allow-origin"), std::string("https://pf.test"));
	CHECK_EQ(site.send("POST", "/api/projects/x/nope").body, std::string(R"({"error":"local_origin_required"})"));
	CHECK_EQ(site.send("POST", "/api/projects/", self).status, 404);	//末尾の "/" は別のパス
	const auto preflight = site.send("OPTIONS", "/api/projects/x/revision-tasks", self);
	CHECK_EQ(preflight.status, 204);
	CHECK_EQ(preflight.headers.get("access-control-allow-methods"), std::string("GET,POST,PUT,PATCH,DELETE,OPTIONS"));
	CHECK_EQ(preflight.headers.get("access-control-allow-headers"), std::string("content-type,authorization"));
	CHECK_EQ(site.send("OPTIONS", "/x", { { "origin", "https://evil.test" } }).status, 403);
	const auto head = site.send("HEAD", "/api/health");
	CHECK_EQ(head.status, 200);
	CHECK(head.body.empty());
}

TEST_CASE("http: 複数人モードでは API だけが認証を求める") {
	Site site(false);
	CHECK_EQ(site.send("GET", "/api/health").status, 200);
	CHECK_EQ(site.send("GET", "/api/auth/me").body, std::string(R"({"error":"unauthorized"})"));
	CHECK_EQ(site.send("GET", "/api/auth/me", { { "authorization", "Bearer x" } }).body, std::string(R"({"error":"invalid_token"})"));
	const auto me = site.send("GET", "/api/auth/me", { { "authorization", "Bearer good" }, { "origin", "https://anywhere.test" } });
	CHECK_EQ(me.body, std::string(R"({"userId":"user-1","displayName":null,"role":"general","projectKey":"praeforma"})"));
	CHECK_EQ(me.headers.get("access-control-allow-origin"), std::string("*"));
	CHECK_EQ(me.headers.get("vary"), std::string("Origin"));
	CHECK_EQ(site.send("GET", "/api/projects/x/nope").status, 404);	//認証はルートごと
	CHECK_EQ(site.send("GET", "/api/nope").status, 404);
	CHECK_EQ(site.send("GET", "/").body, std::string("404 Not Found"));	//静的配信は個人用モードだけ
	CHECK_EQ(site.send("OPTIONS", "/api/projects/x/revision-tasks").status, 204);
}

TEST_CASE("areas: 11 の範囲がそろい、名前が重ならない") {
	std::set<std::string> names;
	for (const auto& area : areas::all()) names.insert(area.name);
	CHECK_EQ(names.size(), std::size_t{11});
}

PF_TEST_MAIN()
