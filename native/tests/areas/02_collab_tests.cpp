// Domain: collaborative-editing
//WebSocket /ws/edit: 突き合わせ (suites/02-collab.mjs) にしにくい、時間・順番・壊れた入力を確かめる (DB なし。本物の接続先は使わない)
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "check.hpp"
#include "pf/areas/a02_collab/collab.hpp"
#include "pf/areas/a02_collab/message.hpp"
#include "pf/areas/areas.hpp"
#include "portus/event_loop.hpp"
#include "portus/http.hpp"
#include "portus/net.hpp"
#include "portus/ws.hpp"

using namespace pf;
using namespace std::chrono_literals;

namespace {

//"user:名前" を通す。"slow:名前" は遅れて通す
struct FakeVerifier : auth::TokenVerifier {
	std::optional<auth::Identity> verify(const std::string& token) override {
		if (token.starts_with("slow:")) std::this_thread::sleep_for(150ms);
		else if (!token.starts_with("user:")) return std::nullopt;
		return auth::Identity{ token.substr(5), "general", std::nullopt, std::nullopt };
	}
};

//DB を使わずに役割を決める
std::optional<std::string> owner_role(const std::string&, const std::string&) { return "owner"; }

struct Client {
	portus::EventLoop& loop;
	std::shared_ptr<portus::WebSocket> ws;
	std::mutex mutex;
	std::condition_variable changed;
	std::vector<std::string> received;
	std::optional<int> closed;
	std::string reason;
	bool opened = false;

	Client(portus::EventLoop& loop_, int port, const std::string& query = "?project=p1", bool answer_ping = false) : loop(loop_) {
		loop.dispatch_sync([&] {
			ws = portus::connect_websocket(loop, "ws://127.0.0.1:" + std::to_string(port) + "/ws/edit" + query);
			ws->on_open = [this] { update([&] { opened = true; }); };
			ws->on_message = [this, answer_ping](std::string_view data, bool) {
				update([&] { received.emplace_back(data); });
				if (answer_ping && data.starts_with(R"({"type":"ping")")) ws->send(R"({"type":"pong"})");
			};
			ws->on_close = [this](int code, std::string_view why) {
				update([&] {
					closed = code;
					reason = why;
				});
			};
		});
		wait([&] { return opened || closed; });
	}
	//コールバックは this を持つ。ループの上で閉じ、on_close が済んでから壊す
	~Client() {
		loop.dispatch_sync([&] { ws->terminate(); });
		wait([&] { return closed.has_value(); });
		loop.dispatch_sync([] {});
	}

	void update(const std::function<void()>& change) {
		std::lock_guard lock(mutex);
		change();
		changed.notify_all();
	}
	bool wait(const std::function<bool()>& done, std::chrono::milliseconds limit = 5s) {
		std::unique_lock lock(mutex);
		return changed.wait_for(lock, limit, done);
	}
	bool wait_count(std::size_t count) {
		return wait([&] { return received.size() >= count; });
	}
	std::string at(std::size_t index) {
		std::lock_guard lock(mutex);
		return index < received.size() ? received[index] : "(none)";
	}
	std::size_t count(std::string_view prefix) {
		std::lock_guard lock(mutex);
		return static_cast<std::size_t>(std::count_if(received.begin(), received.end(), [&](const std::string& text) { return text.starts_with(prefix); }));
	}
	//hello と、自分が入った presence まで待つ
	void join(const std::string& name) {
		ws->send(R"({"type":"auth","token":"user:)" + name + R"("})");
		CHECK(wait_count(2));
		CHECK(at(0).starts_with(R"({"type":"hello","session_id":")"));
	}
};

struct Server {
	portus::LoopThread loop;
	portus::LoopThread client_loop;
	http::AppContext app;
	std::unique_ptr<Runtime> runtime;
	std::unique_ptr<portus::HttpServer> server;
	int port = 0;

	explicit Server(collab::Options options = { .role_of = owner_role }) {
		app.token_verifier = std::make_shared<FakeVerifier>();
		runtime = std::make_unique<Runtime>(loop.loop());
		portus::HttpServerOptions http;
		http.websocket_upgrade = collab::make_upgrade(app, *runtime, options);
		server = std::make_unique<portus::HttpServer>(loop.loop(), std::move(http));
		port = server->listen(0);
	}
	~Server() {
		server->close();
		runtime->stop();
	}
};

//session_id は毎回変わるので記号にする
std::string masked(std::string text) {
	const std::string key = "\"session_id\":\"";
	for (std::size_t at = text.find(key); at != std::string::npos; at = text.find(key, at + 1)) text.replace(at + key.size(), 26, "*");
	return text;
}

//マスクした小さいフレーム。1 バイト目 (FIN・予約ビット・種別) をそのまま選べる
std::string raw_frame(unsigned char first, const std::string& payload) {
	std::string out{ static_cast<char>(first), static_cast<char>(0x80 | payload.size()), 0, 0, 0, 0 };
	return out + payload;
}

//生のソケットで切り替えてから bytes を送り、返った close フレームの番号を読む
int close_code_after(int port, const std::string& bytes) {
	const portus::socket_t fd = portus::connect_tcp("127.0.0.1", port, 2000);
	const std::string text = "GET /ws/edit?project=p1 HTTP/1.1\r\nHost: x\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n"
		"Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: AAAAAAAAAAAAAAAAAAAAAA==\r\n\r\n" + bytes;
	portus::socket_send(fd, text.data(), text.size());
	std::string in;
	const auto until = std::chrono::steady_clock::now() + 5s;
	int code = 0;
	while (code == 0 && std::chrono::steady_clock::now() < until) {
		char buffer[1024];
		const auto n = portus::socket_recv(fd, buffer, sizeof buffer);
		if (n > 0) in.append(buffer, static_cast<std::size_t>(n));
		else std::this_thread::sleep_for(5ms);
		const std::size_t head = in.find("\r\n\r\n");
		if (head == std::string::npos || in.size() < head + 8) continue;
		const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(in[head + 4 + i]); };
		if (byte(0) == 0x88) code = byte(2) << 8 | byte(3);
	}
	portus::close_socket(fd);
	return code;
}

}

TEST_CASE("collab: 送った文字列の読み方は JSON.parse と typeof に合わせる") {
	CHECK(!collab::parse_message("{").is_json);
	CHECK(!collab::parse_message("\xEF\xBB\xBF{}").is_json);	//Buffer の toString は BOM を残し、JSON.parse が拒む
	CHECK(collab::parse_message("null").is_null);
	const auto number = collab::parse_message("5");
	CHECK(number.is_json && !number.is_null && !number.type);
	CHECK(!collab::parse_message(R"({"type":1,"op":null})").type);
	CHECK_EQ(collab::parse_message(R"({"payload":{"b":1.0,"2":"\ud800","1":1e400}})").payload.value_or("-"), std::string(R"({"1":null,"2":"\ud800","b":1})"));
	CHECK_EQ(collab::parse_message(R"({"payload":false})").payload.value_or("-"), std::string("false"));
	CHECK_EQ(collab::parse_message(R"({"payload":1e400})").payload.value_or("-"), std::string("null"));
	CHECK(!collab::parse_message(R"({"payload":null})").payload);
	CHECK_EQ(collab::parse_message("{\"type\":\"\xFF\"}").type.value_or("-"), std::string("\xEF\xBF\xBD"));
	CHECK_EQ(collab::db_text(collab::parse_message(R"({"op":"a\udc00b"})").op.value_or("-")), std::string("a\xEF\xBF\xBD" "b"));
	CHECK_EQ(collab::db_text("\xED\x95\x9C"), std::string("\xED\x95\x9C"));	//한 はサロゲートではない
	CHECK_THROWS(collab::db_text(collab::parse_message(R"({"op":"a\u0000"})").op.value_or("-")));
}

TEST_CASE("collab: 役割を引けない間とメンバーでない人は受けない。編集の役割でなければ op だけを断る") {
	const auto refused = [](Server& server, const std::string& code, int close_code) {
		Client client(server.client_loop.loop(), server.port);
		client.ws->send(R"({"type":"auth","token":"user:a"})");
		CHECK(client.wait([&] { return client.closed.has_value(); }));
		CHECK(client.at(0).starts_with(R"({"type":"error","code":")" + code + "\""));
		CHECK_EQ(client.closed.value_or(0), close_code);
	};
	Server unavailable({});
	refused(unavailable, "db_unavailable", 4013);
	Server outsider({ .role_of = [](const std::string&, const std::string&) { return std::nullopt; } });
	refused(outsider, "forbidden", 4003);

	Server readers({ .role_of = [](const std::string& project, const std::string&) { return project == "p1" ? std::optional<std::string>("viewer") : std::nullopt; } });
	Client viewer(readers.client_loop.loop(), readers.port);
	viewer.join("v");
	viewer.ws->send(R"({"type":"op","op":"set","target_kind":"spec","target_id":"s"})");
	CHECK(viewer.wait_count(3));
	CHECK_EQ(viewer.at(2), std::string(R"({"type":"error","code":"forbidden","message":"role not allowed to send ops"})"));
	CHECK(!viewer.closed);
}

TEST_CASE("collab: 参加した後は、DB に書けなくても配送・退出は続く") {
	Server server;
	Client a(server.client_loop.loop(), server.port), b(server.client_loop.loop(), server.port);
	a.join("a");
	CHECK_EQ(masked(a.at(1)), std::string(R"({"type":"presence","users":[{"user_id":"a","display_name":null,"session_id":"*","cursor":null}]})"));
	b.join("b");
	CHECK(a.wait_count(3));
	a.ws->send(R"({"type":"op","op":"set","target_kind":"spec","target_id":"s","payload":{"x":"\ud800"},"prev_version":2})");
	CHECK(b.wait_count(3));
	CHECK_EQ(masked(b.at(2)), std::string(R"({"type":"op","id":null,"op":"set","target_kind":"spec","target_id":"s","payload":{"x":"\ud800"},"prev_version":2,"user_id":"a","session_id":"*","created_at":null})"));
	b.ws->close();
	CHECK(a.wait_count(4));
	CHECK_EQ(masked(a.at(3)), masked(a.at(1)));
}

TEST_CASE("collab: 1 接続の中は届いた順に処理する (auth の検証を待つ間の分も)") {
	Server server;
	Client watcher(server.client_loop.loop(), server.port), sender(server.client_loop.loop(), server.port);
	watcher.join("w");
	sender.ws->send(R"({"type":"auth","token":"slow:s"})");
	const std::string big(200'000, 'x');	//背景のスレッドで読む大きさ
	for (int i = 0; i < 20; ++i) {
		const std::string payload = i % 5 == 0 ? big : "";
		sender.ws->send(R"({"type":"op","op":"n)" + std::to_string(i) + R"(","target_kind":"k","target_id":"t","payload":")" + payload + "\"}");
	}
	sender.ws->send(R"({"type":"cursor","payload":7})");
	CHECK(watcher.wait_count(24));	//hello・自分の presence・相手の presence・op 20・cursor
	for (int i = 0; i < 20; ++i) CHECK(watcher.at(3 + i).starts_with(R"({"type":"op","id":null,"op":"n)" + std::to_string(i) + "\""));
	CHECK(watcher.at(23).ends_with(R"("cursor":7}]})"));
}

TEST_CASE("collab: pong の無い相手だけを切る") {
	Server server({ .ping_interval = 150ms, .role_of = owner_role });
	Client alive(server.client_loop.loop(), server.port, "?project=p1", true), silent(server.client_loop.loop(), server.port);
	alive.join("alive");
	silent.join("silent");
	CHECK(silent.wait([&] { return silent.closed.has_value(); }));
	CHECK_EQ(silent.closed.value_or(0), 1006);
	CHECK_EQ(silent.count(R"({"type":"ping","ts":)"), std::size_t{1});
	CHECK(alive.wait([&] { return alive.received.size() >= 4 && alive.received.back().starts_with(R"({"type":"ping")"); }));
	std::this_thread::sleep_for(500ms);
	CHECK(!alive.closed);
	CHECK(alive.count(R"({"type":"ping")") >= 3);
	//残った人へ、減った presence が届いている
	CHECK_EQ(alive.count(R"({"type":"presence")"), std::size_t{3});
}

TEST_CASE("collab: 認証していない相手には ping を送らない") {
	Server server({ .ping_interval = 50ms, .role_of = owner_role });
	Client idle(server.client_loop.loop(), server.port);
	std::this_thread::sleep_for(250ms);
	CHECK(!idle.closed);
	CHECK_EQ(idle.at(0), std::string("(none)"));
}

TEST_CASE("collab: 規約に合わないフレームは番号を付けて閉じ、ほかの接続は続く") {
	Server server;
	Client other(server.client_loop.loop(), server.port), sender(server.client_loop.loop(), server.port);
	other.join("o");
	CHECK_EQ(close_code_after(server.port, raw_frame(0x83, "x")), 1002);			//使われていない種別
	CHECK_EQ(close_code_after(server.port, raw_frame(0x81, "\xFF")), 1007);			//文字列なのに UTF-8 でない
	CHECK_EQ(close_code_after(server.port, std::string("\x81\xFF\x00\x00\x00\x00\x7F\xFF\xFF\xFF", 10)), 1009);	//大きすぎる長さは本体を待たずに断る
	sender.ws->send_binary("\xFF");
	CHECK(sender.wait_count(1));
	CHECK_EQ(sender.at(0), std::string(R"({"type":"error","code":"bad_json","message":"invalid json"})"));
	sender.ws->send(R"({"type":"auth","token":"user:s"})");
	CHECK(other.wait_count(3));
	CHECK(!other.closed && !sender.closed);
}

TEST_CASE("collab: 待っているメッセージが上限を超えた接続は切る") {
	Server server({ .max_queued = 1000, .role_of = owner_role });
	Client client(server.client_loop.loop(), server.port);
	client.ws->send(R"({"type":"auth","token":"slow:s"})");
	for (int i = 0; i < 4; ++i) client.ws->send(R"({"type":"cursor","payload":")" + std::string(400, 'x') + "\"}");
	CHECK(client.wait([&] { return client.closed.has_value(); }));
}

TEST_CASE("collab: project の無い接続は受けない。個人用モードでは設定しない") {
	Server server;
	for (const char* query : { "", "?project=", "?other=1" }) {
		Client refused(server.client_loop.loop(), server.port, query);
		CHECK(!refused.opened);
	}
	Client encoded(server.client_loop.loop(), server.port, "?x=1&project=a%20b+c&project=other");
	CHECK(encoded.opened);

	Runtime runtime(server.loop.loop());
	const areas::Area area = areas::collab();
	http::AppContext app;
	area.prepare(app, runtime);
	for (const bool local : { true, false }) {
		portus::HttpServerOptions options;
		app.config.local_mode = local;
		area.configure(options, app);
		CHECK(options.websocket_upgrade.has_value() != local);
	}
}

PF_TEST_MAIN()
