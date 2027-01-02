// Domain: declared-frontend
#include "pf/areas/a13_frontend/door.hpp"

#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include <set>

#include "pf/areas/a13_frontend/shapes.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/middleware.hpp"
#include "portus/crypto.hpp"

namespace pf::frontend {

namespace {

constexpr std::int64_t kIdleMs = 60LL * 60'000;
constexpr int kPollMs = 30'000;	//次に読むまでの間
constexpr double kBurst = 60;
constexpr double kPerSecond = 2;
constexpr std::size_t kMaxReads = 12;
constexpr std::size_t kMaxConnections = 1'000;
constexpr std::size_t kMaxActs = 2'000;
constexpr std::size_t kMaxName = 100;
constexpr std::size_t kMarkLength = 32;

Answer refused(int status, const std::string& error, const std::string& message = "") {
	Answer out{ .status = status, .body = Json{ { "error", error } } };
	if (!message.empty()) out.body["message"] = message;
	return out;
}
Answer wrong(const std::string& message) { return refused(400, "invalid_body", message); }

std::string digest(const std::string& text) { return portus::hex(portus::sha256(text)); }

std::string text(const Json& object, const char* name) {
	const auto it = object.find(name);
	return it == object.end() || !it->is_string() ? std::string() : it->get<std::string>();
}
bool plain_name(const std::string& value) {
	return !value.empty() && value.size() <= kMaxName && value.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == std::string::npos;
}
bool only(const Json& object, std::initializer_list<std::string_view> names) {
	return object.is_object() && std::ranges::all_of(object.items(), [&](const auto& item) { return std::ranges::find(names, item.key()) != names.end(); });
}

}

Answer Door::handle(const std::string& verb, const Json& ask, const std::string& who) {
	if (!ask.is_object()) return wrong("JSON の object を送る");
	if (verb == "connect") return connect(ask, who);
	if (verb == "sync") return sync(ask, who);
	if (verb == "act") return act(ask, who);
	if (verb == "close") return close(ask, who);
	return refused(404, "not_found");
}

void Door::tidy(std::int64_t now) {
	std::erase_if(connections_, [&](const auto& item) { return now - item.second.seen_at > kIdleMs; });
	std::erase_if(acts_, [&](const auto& item) { return item.second.state != Act::State::running && now - item.second.at > kIdleMs; });
	while (connections_.size() >= kMaxConnections) connections_.erase(std::ranges::min_element(connections_, {}, [](const auto& item) { return item.second.seen_at; }));
}

Answer Door::connect(const Json& ask, const std::string& who) {
	if (!only(ask, { "contract", "page" })) return wrong("contract と page だけを送る");
	if (text(ask, "contract") != kContract) {
		Answer out = refused(409, "contract_not_supported", "画面の契約の版が合わない。画面を読み直す");
		out.body["contracts"] = Json::array({ kContract });
		return out;
	}
	const std::int64_t now = now_ms_();
	const std::string session = "ui_" + portus::base64url_encode(portus::random_bytes(32));
	{
		const std::lock_guard lock(mutex_);
		tidy(now);
		connections_[session] = { .who = who, .seen_at = now, .left = kBurst, .filled_at = now };
	}
	Json reads = Json::array(), writes = Json::array(), humans = Json::array();
	for (const ScreenOperation& one : screen_operations()) (one.level == Level::read ? reads : one.level == Level::write ? writes : humans).push_back(one.name);
	return { 200, Json{ { "contract", kContract }, { "session", session }, { "user", who }, { "reads", std::move(reads) }, { "writes", std::move(writes) }, { "humans", std::move(humans) },
		{ "limits", { { "readsPerSync", kMaxReads }, { "burst", kBurst }, { "perSecond", kPerSecond }, { "idleMs", kIdleMs } } }, { "nextInMs", kPollMs }, { "now", now } } };
}

//接続と回数を確かめる。通さない時だけ stopped に断りを入れて false
bool Door::enter(const Json& ask, const std::string& who, Answer& stopped) {
	const std::int64_t now = now_ms_();
	const std::lock_guard lock(mutex_);
	const auto found = connections_.find(text(ask, "session"));
	if (found == connections_.end() || found->second.who != who || now - found->second.seen_at > kIdleMs) {
		stopped = refused(409, "not_connected", "接続が無いか、終わっている。connect からやり直す");
		return false;
	}
	Connection& connection = found->second;
	connection.seen_at = now;
	connection.left = std::min(kBurst, connection.left + static_cast<double>(std::max<std::int64_t>(0, now - connection.filled_at)) * kPerSecond / 1000);
	connection.filled_at = now;
	if (connection.left < 1) {
		stopped = refused(429, "too_fast", "続けて呼び過ぎた");
		stopped.body["retryAfterMs"] = 1000;
		return false;
	}
	connection.left -= 1;
	return true;
}

Answer Door::run(const ScreenOperation& operation, const Json& input) {
	try {
		Call call(app_, input);
		return { 200, operation.run(call) };
	} catch (const http::AppError& e) {
		return refused(e.status(), e.error());
	} catch (const std::exception& e) {
		if (const auto error = http::database_refusal(e)) return refused(error->status(), error->error());
		throw;
	}
}

Answer Door::sync(const Json& ask, const std::string& who) {
	if (!only(ask, { "session", "reads", "known" })) return wrong("session・reads・known だけを送る");
	if (Answer stopped; !enter(ask, who, stopped)) return stopped;
	const auto reads = ask.find("reads");
	const Json known = ask.value("known", Json::object());
	if (reads == ask.end() || !reads->is_array() || reads->empty() || reads->size() > kMaxReads) return wrong("reads は 1 から " + std::to_string(kMaxReads) + " 件");
	if (!known.is_object()) return wrong("known は {key: 印}");
	struct Item {
		std::string key;
		const ScreenOperation* operation;
		Json input;
	};
	std::vector<Item> items;
	std::set<std::string> keys;
	for (const Json& read : *reads) {
		if (!only(read, { "key", "op", "input" })) return wrong("reads の中は key・op・input だけ");
		const std::string key = text(read, "key");
		if (!plain_name(key) || !keys.insert(key).second) return wrong("key は英数字と - _ で、重ねない");
		const ScreenOperation* operation = find_operation(text(read, "op"));
		if (!operation || operation->level != Level::read) return refused(403, "operation_not_listed", "読む操作の一覧に無い: " + key);
		Json input = read.value("input", Json::object());
		if (const auto bad = mismatch(operation->input_schema, input)) return wrong(key + ": " + *bad);
		items.push_back({ key, operation, std::move(input) });
	}
	Json results = Json::array();
	for (const Item& item : items) {
		Answer answer;
		try {
			answer = run(*item.operation, item.input);
		} catch (const std::exception& e) {
			std::fprintf(stderr, "[ui] %s failed: %s\n", item.operation->name.c_str(), e.what());
			answer = refused(500, "read_failed");
		}
		const std::string mark = digest(std::to_string(answer.status) + lapilli::json::stringify(answer.body)).substr(0, kMarkLength);
		Json one{ { "key", item.key }, { "mark", mark }, { "at", now_ms_() } };
		if (text(known, item.key.c_str()) == mark) one["state"] = "same";
		else if (answer.status < 300) one.update({ { "state", "changed" }, { "data", std::move(answer.body) } });
		else one.update({ { "state", "failed" }, { "status", answer.status }, { "error", answer.body["error"] }, { "message", answer.body.value("message", Json(nullptr)) } });
		results.push_back(std::move(one));
	}
	return { 200, Json{ { "results", std::move(results) }, { "nextInMs", kPollMs }, { "now", now_ms_() } } };
}

Answer Door::act(const Json& ask, const std::string& who) {
	if (!only(ask, { "session", "requestId", "op", "input" })) return wrong("session・requestId・op・input だけを送る");
	if (Answer stopped; !enter(ask, who, stopped)) return stopped;
	const std::string request_id = text(ask, "requestId");
	if (!plain_name(request_id)) return wrong("requestId は英数字と - _");
	const ScreenOperation* operation = find_operation(text(ask, "op"));
	if (!operation || operation->level == Level::read) return refused(403, "operation_not_listed", "行える操作の一覧に無い");
	const Json input = ask.value("input", Json::object());
	if (const auto bad = mismatch(operation->input_schema, input)) return wrong(*bad);
	const std::string key = who + "\n" + request_id, what = digest(operation->name + "\n" + lapilli::json::stringify(input));
	{
		const std::lock_guard lock(mutex_);
		if (const auto before = acts_.find(key); before != acts_.end()) {
			if (before->second.what != what) return refused(409, "request_id_reused", "同じ requestId で、別の操作か別の中身が来た");
			if (before->second.state == Act::State::running) return refused(409, "in_progress", "同じ requestId の操作が、まだ終わっていない");
			if (before->second.state == Act::State::unknown) return refused(409, "unknown", "前の操作が行われたか分からない。一覧で確かめてから、もう一度行う");
			Answer again = before->second.answer;
			again.body["repeated"] = true;
			return again;
		}
		tidy(now_ms_());
		//控えられない時は行わない。2 度行うよりよい
		if (acts_.size() >= kMaxActs) return refused(503, "busy");
		acts_.insert_or_assign(key, Act{ .state = Act::State::running, .what = what, .answer = Answer(), .at = now_ms_() });
	}
	const auto keep = [&](Act::State state, const Answer& answer) {
		const std::lock_guard lock(mutex_);
		acts_.insert_or_assign(key, Act{ .state = state, .what = what, .answer = answer, .at = now_ms_() });
	};
	try {
		const Answer answer = run(*operation, input);
		keep(Act::State::done, answer);
		return answer;
	} catch (const std::exception& e) {
		std::fprintf(stderr, "[ui] act %s has no result: %s\n", operation->name.c_str(), e.what());
		const Answer answer = refused(409, "unknown", "行われたか分からない。一覧で確かめてから、もう一度行う");
		keep(Act::State::unknown, answer);
		return answer;
	}
}

Answer Door::close(const Json& ask, const std::string& who) {
	if (!only(ask, { "session" })) return wrong("session だけを送る");
	const std::lock_guard lock(mutex_);
	const auto found = connections_.find(text(ask, "session"));
	const bool mine = found != connections_.end() && found->second.who == who;
	if (mine) connections_.erase(found);
	return { 200, Json{ { "closed", mine } } };
}

}
