// Domain: service-link
#pragma once
//チェーンで答える操作 (今は spec.structure.compose だけ)。受付、規定時間、push、保持は celeritas::ChainService が持つ
//  ここは、受け付けてよいかの確かめと、台帳 (chain::Ledger)、作業 (structure::Composer) をつなぐ
//  定義は spec/interface/service-link.md と spec/interface/spec-structure.md
//  Thread-safety: thread-safe
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <celeritas/chain_service.hpp>

#include "pf/areas/a11_structure/compose.hpp"
#include "pf/auth/identity.hpp"
#include "pf/chain/ledger.hpp"
#include "pf/http/app.hpp"

namespace pf::service_link {

inline constexpr std::uint16_t kComposeOperation = 0x0608;
inline constexpr const char* kComposeName = "spec.structure.compose";

class Chains {
public:
	//だれの操作として始めるか。断るなら Refused
	using Authorize = std::function<auth::Identity(const celeritas::Caller& caller)>;

	//台帳を読んで、途中だったチェーンを終わらせる。読めなければ例外 (二度動かさないために、始めない)
	//  起動の時に DB が無ければ、始める要求をすべて断る
	Chains(const http::AppContext& app, Authorize authorize, std::function<bool(const std::string& subject)> subject_valid);
	~Chains();
	Chains(const Chains&) = delete;
	Chains& operator=(const Chains&) = delete;

	//Node に載せる操作。ReadChain と CancelChain も入る。一度だけ呼ぶ
	std::vector<celeritas::Operation> operations();

	//その利用者の、まだ保持しているチェーンがあるか。偽なら、失効を見張らなくてよい
	//  答えを届け終えた後も、保持している間は真になる。ChainService に has_work_for ができたら、そちらへ替える
	bool has_work_for(const std::string& subject);
	void revoke_subject(const std::string& subject) { service_.revoke_subject(subject); }
	void revoke_all_subjects() { service_.revoke_all_subjects(); }

	//作業を取り消して終わるのを待つ。Node を止めた後に呼ぶ。途中だったチェーンは、次の起動で終わらせる
	void stop();

private:
	celeritas::ChainServiceOptions options(std::function<bool(const std::string&)> subject_valid);
	std::optional<celeritas::Refusal> check(const celeritas::Request& request);
	void begin(const portus::ChainKey& key, const celeritas::Request& request);
	void restore();
	bool retained(const portus::ChainKey& key);

	const http::AppContext& app_;
	const Authorize authorize_;
	std::optional<chain::Ledger> ledger_;	//DB が無ければ空
	std::mutex mutex_;
	std::map<portus::ChainKey, std::string> subjects_;	//チェーンを始めた利用者
	celeritas::ChainService service_;
	std::unique_ptr<structure::Composer> composer_;	//service_ より先に止める
};

}
