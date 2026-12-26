// Domain: native-server
#pragma once
//ほかのサービスを、サービス間の接続で呼ぶための差し込み口。運ぶ側 (areas/a12_service_link) が開き、呼ぶ側はここだけを見る
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "portus/json.hpp"

namespace pf::net {

struct ServiceRequest {
	std::string service;	//相手の code
	std::uint16_t operation = 0;
	std::uint16_t contract_version = 1;
	std::uint16_t unauthenticated = 0;	//相手が「資格を確かめられない」と断る番号。資格を取り直して、一度だけやり直す
	portus::Json params;
	std::chrono::milliseconds wait{ 5000 };
};

struct ServiceAnswer {
	struct Refusal {
		std::uint16_t code = 0;
		bool retryable = false;
		std::string message;
	};
	std::optional<portus::Json> body;	//成功の応答
	std::optional<Refusal> refused;	//相手が断った
	std::string reason;	//上の二つが空のとき。相手に届いたかは分からない
};

//Thread-safety: thread-safe
class ServiceCalls {
public:
	using Call = std::function<ServiceAnswer(const ServiceRequest& request)>;

	void open(Call call);
	void close();	//後の要求は送らない。動いている要求の終わりは待たない
	//答えか wait の時間切れまで待つ。イベントループからは呼ばない
	ServiceAnswer call(const ServiceRequest& request) const;

private:
	mutable std::mutex mutex_;
	std::shared_ptr<const Call> call_;
};

}
