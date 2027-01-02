// Domain: declared-frontend
#pragma once
//画面の口 (MONAD の画面、FORMAT_SCREEN.md §7)。connect・sync・act・close の 4 つだけで、操作の表 (operations.hpp) を名前で呼ぶ
//  だれか (identity) と、別の画面からの呼び出しでないこと (Origin) は、ここへ来る前に確かめてある
//  確かめる順: 接続 → 回数 → 操作の表 → 入力の形 → 操作ごとの役割
//Thread-safety: thread-safe
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>

#include "lapilli/json.hpp"
#include "pf/areas/a13_frontend/operations.hpp"
#include "pf/http/app.hpp"

namespace pf::frontend {

struct Answer {
	int status = 200;
	Json body = Json::object();
};

class Door {
public:
	Door(const http::AppContext& app, std::function<std::int64_t()> now_ms) : app_(app), now_ms_(std::move(now_ms)) {}

	//verb は connect・sync・act・close のどれか。who は利用者
	Answer handle(const std::string& verb, const Json& ask, const std::string& who);

private:
	struct Connection {
		std::string who;
		std::int64_t seen_at = 0;
		double left = 0;
		std::int64_t filled_at = 0;
	};
	//行った操作の控え。同じ requestId を 2 回行わない。メモリだけに持つ
	struct Act {
		enum class State { running, done, unknown };
		State state = State::running;
		std::string what;
		Answer answer;
		std::int64_t at = 0;
	};
	Answer connect(const Json& ask, const std::string& who);
	Answer sync(const Json& ask, const std::string& who);
	Answer act(const Json& ask, const std::string& who);
	Answer close(const Json& ask, const std::string& who);
	bool enter(const Json& ask, const std::string& who, Answer& stopped);
	Answer run(const ScreenOperation& operation, const Json& input);
	void tidy(std::int64_t now);

	const http::AppContext& app_;
	std::function<std::int64_t()> now_ms_;
	std::mutex mutex_;	//下の 2 つ
	std::map<std::string, Connection> connections_;
	std::map<std::string, Act> acts_;	//"人\nrequestId" → 控え
};

}
