// Domain: management-events
//Cc 連携・管理イベント・最近の出来事。期待値は Node 版のコードから作った tests/fixtures/08-management.json
//  (tools/gen-08-management-fixtures.mjs)。待ち行列の時間の決まりは、時計とタイマーを差し替えて確かめる
#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <thread>

#include "check.hpp"
#include "pf/events/audit_actions.hpp"
#include "pf/areas/a08_management/cc_client.hpp"
#include "pf/areas/a08_management/management_event.hpp"
#include "pf/areas/a08_management/management_queue.hpp"
#include "pf/areas/a08_management/project_events.hpp"
#include "pf/areas/a08_management/spec_slice.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"
#include "portus/event_loop.hpp"
#include "portus/http.hpp"

using namespace pf;
using namespace pf::management;
using pf::events::management_audit_action;
using namespace std::chrono_literals;
using lapilli::Json;

namespace {

const Json& fixture() {
	static const Json data = [] {
		std::ifstream in(std::string(PF_TEST_FIXTURES) + "/08-management.json", std::ios::binary);
		std::ostringstream text;
		text << in.rdbuf();
		return json::js_parse_body(text.str()).value();
	}();
	return data;
}

Text text(const Json& row, const char* key) {
	const Json& value = row.at(key);
	return value.is_null() ? std::nullopt : Text(value.get<std::string>());
}
std::optional<std::int64_t> time_of(const Json& row) {
	const Json& value = row.at("created_at");
	return value.is_null() ? std::nullopt : std::optional(static_cast<std::int64_t>(value.get<double>()));
}

const char* name_of(Delivery d) { return d == Delivery::delivered ? "delivered" : d == Delivery::refused ? "refused" : "retry"; }

ManagementEvent event_named(const std::string& key) {
	ManagementEvent event;
	event.event_key = key;
	return event;
}

//手で進める時計とタイマー。Runtime::after と同じく、取り消した後のタイマーは動かない
struct FakeTime {
	struct Timer {
		ManagementEventQueue::Clock::time_point at;
		std::function<void()> task;
		std::shared_ptr<bool> cancelled;
	};
	ManagementEventQueue::Clock::time_point now{};
	std::vector<Timer> timers;
	std::vector<std::string> sent, warnings;
	std::function<Delivery(const ManagementEvent&)> answer = [](const ManagementEvent&) { return Delivery::delivered; };

	std::shared_ptr<ManagementEventQueue> queue() {
		return std::make_shared<ManagementEventQueue>(ManagementEventQueue::Hooks{
			.send = [this](const ManagementEvent& event, const portus::FetchCancelFlag&) { sent.push_back(event.event_key); return answer(event); },
			.after = [this](std::chrono::milliseconds delay, std::function<void()> task) {
				auto cancelled = std::make_shared<bool>(false);
				timers.push_back({ now + delay, std::move(task), cancelled });
				return [cancelled] { *cancelled = true; };
			},
			.warn = [this](const std::string& message) { warnings.push_back(message); },
			.now = [this] { return now; },
		});
	}
	//duration の間に来るタイマーを時刻の順に動かす
	void advance(std::chrono::milliseconds duration) {
		const auto end = now + duration;
		for (;;) {
			const auto it = std::min_element(timers.begin(), timers.end(), [](const Timer& a, const Timer& b) { return a.at < b.at; });
			if (it == timers.end() || it->at > end) break;
			const Timer timer = *it;
			timers.erase(it);
			now = std::max(now, timer.at);
			if (!*timer.cancelled) timer.task();
		}
		now = end;
	}
};

std::string joined(const std::vector<std::string>& items) {
	std::string out;
	for (const auto& item : items) out += (out.empty() ? "" : " ") + item;
	return out;
}

}

TEST_CASE("送り先: Node 版と同じ URL になり、危ない送り先は断る") {
	for (const Json& c : fixture().at("targets")) {
		const EnvLookup env = [&](const std::string& name) {
			const auto it = c.at("env").find(name);
			return it == c.at("env").end() ? std::nullopt : std::optional(it->get<std::string>());
		};
		std::string actual;
		try {
			actual = resolve_management_events_url(env).value_or("(off)");
		} catch (const std::invalid_argument&) {
			actual = "(invalid)";
		}
		const std::string expected = c.contains("throws") ? "(invalid)" : c.at("value").is_null() ? "(off)" : c.at("value").get<std::string>();
		if (actual != expected) std::fprintf(stderr, "env %s\n", c.at("env").dump().c_str());
		CHECK_EQ(actual, expected);
	}
	//Node 版の href は中身の無い "?" と "#" を残す。C++ は落とす (送る先は同じ)
	for (const char* tail : { "?", "#", "?#" }) {
		const auto url = resolve_management_events_url([&](const std::string& name) {
			return name == "CONCORDIA_MANAGEMENT_EVENTS_URL" ? std::optional("https://cc.example.test/e" + std::string(tail)) : std::nullopt;
		});
		CHECK_EQ(url.value_or("-"), std::string("https://cc.example.test/e"));
	}
}

TEST_CASE("イベント: 本文は Node 版と 1 バイトも違わない") {
	for (const Json& c : fixture().at("changes")) {
		const Json& in = c.at("input");
		const events::ManagementChange change{ in.at("entity"), in.at("operation"), in.at("projectId"), in.at("targetId"), in.at("changeId"),
			in.at("observedAt").get<std::string>(), in.contains("origin") ? std::optional(in.at("origin").get<std::string>()) : std::nullopt };
		std::string actual;
		try {
			actual = build_management_event(change, 0).to_json();
		} catch (const std::invalid_argument&) {
			actual = "(invalid)";
		}
		CHECK_EQ(actual, c.contains("throws") ? std::string("(invalid)") : c.at("json").get<std::string>());
	}
	//時刻を渡さない発火点 (再構成の確定) は今の時刻
	CHECK_EQ(build_management_event({ "spec", "updated", "p", "t", "reconstruction:confirmed" }, 123).observed_at, std::int64_t{123});
}

TEST_CASE("イベント: 通知する操作と、応答の分類") {
	for (const Json& c : fixture().at("actions")) {
		const auto event = management_audit_action(c.at("action").get<std::string>());
		const Json actual = event ? Json{ { "entity", event->entity }, { "operation", event->operation } } : Json(nullptr);
		CHECK_EQ(actual.dump(), c.at("event").dump());
	}
	for (const Json& c : fixture().at("statuses"))
		CHECK_EQ(std::string(name_of(classify_management_event_status(static_cast<int>(c.at("status").get<double>())))), c.at("delivery").get<std::string>());
}

TEST_CASE("待ち行列: 1 件ずつ入れた順に送り、待っている同じ event_key は 1 件") {
	FakeTime time;
	const auto queue = time.queue();
	for (const char* key : { "a", "b", "a", "c" }) queue->enqueue(event_named(key));
	CHECK_EQ(joined(time.sent), std::string(""));	//保存する側のスレッドでは送らない
	time.advance(0ms);
	CHECK_EQ(joined(time.sent), std::string("a b c"));
	queue->enqueue(event_named("a"));	//送り終えたものはまた入る
	time.advance(0ms);
	CHECK_EQ(joined(time.sent), std::string("a b c a"));
	CHECK(time.warnings.empty());
}

TEST_CASE("待ち行列: 失敗は 5 秒から倍々で 5 分まで待ち、その間もほかのイベントは送る") {
	FakeTime time;
	const auto queue = time.queue();
	time.answer = [](const ManagementEvent& event) { return event.event_key == "a" ? Delivery::retry : Delivery::delivered; };
	queue->enqueue(event_named("a"));
	time.advance(0ms);
	std::size_t attempts = 1;
	for (const auto wait : { 5s, 10s, 20s, 40s, 80s, 160s, 300s, 300s }) {
		time.advance(wait - 1ms);
		CHECK_EQ(time.sent.size(), attempts);
		time.advance(1ms);
		CHECK_EQ(time.sent.size(), ++attempts);
	}
	queue->enqueue(event_named("b"));
	time.advance(0ms);
	CHECK_EQ(time.sent.back(), std::string("b"));
	time.answer = [](const ManagementEvent&) -> Delivery { throw std::runtime_error("sender"); };	//投げても止まらず、送り直す
	time.advance(300s);
	time.answer = [](const ManagementEvent&) { return Delivery::delivered; };
	time.advance(300s);
	const auto total = time.sent.size();
	time.advance(3600s);
	CHECK_EQ(time.sent.size(), total);
	CHECK(time.warnings.empty());
}

TEST_CASE("待ち行列: 4xx は捨てて警告し、1000 件を超えた分は入れない") {
	FakeTime time;
	const auto queue = time.queue();
	time.answer = [](const ManagementEvent&) { return Delivery::refused; };
	queue->enqueue(event_named("a"));
	time.advance(3600s);
	CHECK_EQ(joined(time.sent), std::string("a"));
	CHECK_EQ(joined(time.warnings), std::string("Concordia refused a management event"));
	time.warnings.clear();
	time.answer = [](const ManagementEvent&) { return Delivery::retry; };
	for (int i = 0; i < 1001; ++i) queue->enqueue(event_named(std::to_string(i)));
	queue->enqueue(event_named("0"));	//待っているものの重複は警告しない
	CHECK_EQ(joined(time.warnings), std::string("queue is full; a management event was dropped"));
	time.sent.clear();
	time.advance(0ms);
	CHECK_EQ(time.sent.size(), std::size_t{1000});
	CHECK_EQ(time.sent.back(), std::string("999"));
}

TEST_CASE("待ち行列: 閉じたら残りを捨て、送っている最中のものも結果を待たない") {
	FakeTime time;
	const auto queue = time.queue();
	time.answer = [&](const ManagementEvent&) { queue->close(); return Delivery::refused; };
	queue->enqueue(event_named("a"));
	queue->enqueue(event_named("b"));
	time.advance(3600s);
	queue->enqueue(event_named("c"));
	time.advance(3600s);
	CHECK_EQ(joined(time.sent), std::string("a"));
	CHECK(time.warnings.empty());
}

TEST_CASE("送信: 認証を付けず、転送に従わず、停止の印で打ち切る") {
	portus::LoopThread loop;
	std::string seen;
	portus::HttpServerOptions options;
	const auto reply = [&](int status, portus::HeaderList headers = {}) {
		return [&seen, status, headers](portus::RequestContext& ctx) {
			seen += ctx.path + "|" + ctx.headers.get("content-type", "-") + "|" + ctx.headers.get("authorization", "-") + "|" + ctx.body + "\n";
			return portus::Reply(status, "", headers);
		};
	};
	options.routes.emplace_back("POST", "/ok", reply(202));
	options.routes.emplace_back("POST", "/moved", reply(302, { { "location", "/ok" } }));
	options.routes.emplace_back("POST", "/bad", reply(409));
	options.routes.emplace_back("POST", "/slow", [](portus::RequestContext&) { std::this_thread::sleep_for(1500ms); return portus::Reply(200, ""); });
	portus::HttpServer server(loop.loop(), std::move(options));
	const std::string base = "http://127.0.0.1:" + std::to_string(server.listen(0));
	const auto event = build_management_event({ "scene", "updated", "p", "t", "audit:1" }, 5);
	CHECK(post_management_event(base + "/ok", event, nullptr) == Delivery::delivered);
	CHECK(post_management_event(base + "/moved", event, nullptr) == Delivery::retry);
	CHECK(post_management_event(base + "/bad", event, nullptr) == Delivery::refused);
	const std::string tail = "|application/json|-|" + event.to_json() + "\n";
	CHECK_EQ(seen, "/ok" + tail + "/moved" + tail + "/bad" + tail);
	const auto cancel = std::make_shared<std::atomic<bool>>(false);
	std::thread stopper([&] { std::this_thread::sleep_for(50ms); *cancel = true; });
	const auto started = std::chrono::steady_clock::now();
	CHECK(post_management_event(base + "/slow", event, cancel) == Delivery::retry);
	CHECK(std::chrono::steady_clock::now() - started < 1s);
	stopper.join();
	server.close();
	CHECK(post_management_event(base + "/ok", event, nullptr) == Delivery::retry);
}

TEST_CASE("Cc: run の状態の畳み方と、環境変数の優先") {
	for (const Json& c : fixture().at("runs")) CHECK_EQ(fold_cc_status(text(c, "raw")), c.at("status").get<std::string>());
	const auto options = [](std::vector<std::pair<std::string, std::string>> env) {
		return load_cc_options([env](const std::string& name) -> std::optional<std::string> {
			for (const auto& [key, value] : env) if (key == name) return value;
			return std::nullopt;
		});
	};
	CHECK(!options({}).configured());
	CHECK_EQ(options({ { "CONCORDIA_URL", "b" } }).url.value_or("-"), std::string("b"));
	CHECK_EQ(options({ { "PRAEFORMA_CC_URL", "a" }, { "CONCORDIA_URL", "b" } }).url.value_or("-"), std::string("a"));
	CHECK(!options({ { "PRAEFORMA_CC_URL", "" }, { "CONCORDIA_URL", "b" } }).configured());	//空の指定は CONCORDIA_URL へ落ちない
}

TEST_CASE("Cc: 対象の節の切り出しは Node 版と同じ") {
	const Json& slices = fixture().at("slices");
	for (const Json& c : slices.at("cases")) {
		const auto slice = slice_spec_for_target(slices.at("model"), c.at("kind"), c.at("id"));
		const Json actual = slice ? Json{ { "title", slice->title }, { "anatomiaDomain", slice->anatomia_domain ? Json(*slice->anatomia_domain) : Json(nullptr) },
			{ "markdown", slice->markdown } } : Json(nullptr);
		CHECK_EQ(actual.dump(), c.at("slice").dump());
	}
}

TEST_CASE("最近の出来事: 併合・並び・省略は Node 版と同じ本文") {
	for (const Json& c : fixture().at("merges")) {
		const Json& in = c.at("input");
		std::vector<FragmentEventRow> fragments;
		for (const Json& r : in.at("fragments")) fragments.push_back({ text(r, "id"), text(r, "content"), text(r, "source"), text(r, "created_by"), time_of(r) });
		std::vector<VersionEventRow> versions;
		for (const Json& r : in.at("versions")) versions.push_back({ text(r, "id"), text(r, "version"), text(r, "kind"), time_of(r) });
		std::vector<AuditEventRow> audits;
		for (const Json& r : in.at("audits"))
			audits.push_back({ text(r, "id"), text(r, "action"), text(r, "target_kind"), text(r, "target_id"), text(r, "actor_display_name"), text(r, "actor_user_id"), time_of(r) });
		CHECK_EQ(project_events_body(fragments, versions, audits, in.at("limit").get<double>()), c.at("body").get<std::string>());
	}
	for (const Json& c : fixture().at("limits")) {
		std::string actual;
		try {
			actual = lapilli::json::number_to_json(parse_event_limit(text(c, "text")));
		} catch (const http::AppError& e) {
			actual = e.error();
		}
		CHECK_EQ(actual, c.contains("throws") ? std::string("invalid_limit") : lapilli::json::number_to_json(c.at("value").get<double>()));
	}
}

PF_TEST_MAIN()
