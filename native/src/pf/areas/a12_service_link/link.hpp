// Domain: service-link
#pragma once
//サービス間の接続。受け口と、ほかのサービスを呼ぶ口を持つ。Cernere に登録した相手だけとつながり、相手ごとの権限を確かめて答える
//  - 相手の一覧と資格は、Cernere との常時セッション (portus::ServiceSession) から受け取る。届くまでは Cernere のほかを認めない
//  - 読み取りはサービスの資格だけで受け、書き込みは利用者の証明も要る。要らない証明が付いた要求も、足りない要求も断る
#include <cstdint>
#include <memory>
#include <string>

#include "pf/areas/a12_service_link/link_config.hpp"
#include "pf/http/app.hpp"
#include "pf/net/service_calls.hpp"

namespace pf::service_link {

//読み取りを許す権限。Cernere の登録で、相手のサービスに付ける
inline constexpr const char* kReadScope = "praeforma:read";
//書き込みを許す権限。これに加えて、利用者がその project でできることだけができる
inline constexpr const char* kWriteScope = "praeforma:write";

//同じ PC での名前。空なら、サービスの名前と同じ (試験で、名前が重ならないようにするため)
struct LocalNames {
	std::string own;
	std::string cernere;
	std::string concordia;
	std::string address = "0.0.0.0";	//LinkConfig::port で待つ IP
};

//Thread-safety: thread-safe
class ServiceLink {
public:
	//待ち受けを始め、Cernere とのセッションを開き続ける。app はこれより長く生かす
	//  鍵を読めない・待ち受けられないなら std::runtime_error。Cernere に届かないだけなら、始めてからつなぎ直す
	ServiceLink(const http::AppContext& app, LinkConfig config, LocalNames names = {});
	~ServiceLink();
	ServiceLink(const ServiceLink&) = delete;
	ServiceLink& operator=(const ServiceLink&) = delete;

	//自分の公開鍵の指紋。Cernere に登録した値と見比べる
	const std::string& key_sha256() const;
	//別の PC から受ける port。待っていなければ 0
	std::uint16_t remote_port() const;
	//Cernere とのセッションが開いているか
	bool connected() const;
	//登録したほかのサービスを呼ぶ。答えか時間切れまで待つ。止めた後は、送らずに戻る
	net::ServiceAnswer call(const net::ServiceRequest& request) const;
	//受け口を閉じ、待っている要求を終わらせる。重ねて呼んでよい
	void stop();

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

}
