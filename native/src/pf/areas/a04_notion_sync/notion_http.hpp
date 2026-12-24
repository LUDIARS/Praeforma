// Domain: notion-sync
#pragma once
//lib/notion-http.ts: Notion API の送り口と、失敗の分類
#include <functional>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>

#include "lapilli/json.hpp"
#include "portus/net.hpp"

namespace pf::notion {

using lapilli::Json;

//rate_limited: retry_at まで送らない。uncertain: 相手に届いたか分からない。rejected: 相手が断った (status)
struct Failure {
	enum class Kind { rate_limited, uncertain, rejected } kind = Kind::uncertain;
	double retry_at = 0;
	int status = 0;
};

//classifyNotionFailure。status が空 = 応答が無い
Failure classify_failure(std::optional<int> status, const std::optional<std::string>& retry_after, double now);

class RequestError : public std::runtime_error {
public:
	explicit RequestError(Failure failure) : std::runtime_error("notion_request_failed"), failure_(failure) {}
	static RequestError uncertain() { return RequestError(Failure{}); }
	const Failure& failure() const noexcept { return failure_; }

private:
	Failure failure_;
};

using Clock = std::function<double()>;	//Date.now
double system_now();

//1 つの token の送り口。429 の待ち時間は project をまたいで覚える。複数のスレッドから同時に使ってよい
//Thread-safety: thread-safe
class Http {
public:
	explicit Http(std::string token, Clock now = system_now) : token_(std::move(token)), now_(std::move(now)) {}

	//path は "/v1" の後ろ。body が無ければ本文を送らない。失敗は RequestError
	//  上流の本文は利用者のデータを含みうるので、失敗の応答の本文は例外にもログにも入れない
	Json request(const std::string& method, const std::string& path, const std::optional<Json>& body, const portus::FetchCancelFlag& cancel);

private:
	std::string token_;
	Clock now_;
	std::mutex mutex_;
	double retry_at_ = 0;
};

}
