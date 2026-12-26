// Domain: management-events
#pragma once
//Concordia への委託を、サービス間の接続で出す・状態を読む (操作 delegation.submit・delegation.read)
//  Concordia の持ち主が承認するまで、AI は動かない。HTTP の口 (cc_client.hpp) とは、設定でどちらかを選ぶ
#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "pf/net/service_calls.hpp"

namespace pf::management {

//依頼文の上限 (JS の length で数える)
inline constexpr std::size_t kMaxDelegationBody = 7000;

struct DelegationRequest {
	std::string request_key;	//同じ値なら、何度送っても委託は一つ
	std::vector<std::string> projects;	//Concordia の登録を探す名前。前から順に試す
	std::string title;	//承認のカードの見出し。長ければ切る
	std::string body;
	std::string reference;	//こちらの対象
};

struct Delegation {
	std::string id;
	std::string status;	//cc_links.status の 4 値
};

//委託の状態を cc_links.status (4 値) に畳む。知らない状態は、終わっていない物として扱う
std::string fold_delegation_state(const std::string& state, bool final);

//依頼文を limit に収める。section が長ければ途中で切り、続きが link にあると書く
//  切らずに収まればそのまま。切っても収まらなければ、limit を超えたまま返す
std::string fit_delegation_body(const std::string& head, const std::string& section, const std::string& link, std::size_t limit = kMaxDelegationBody);

//長すぎる依頼文は、送らずに AppError (cc_prompt_too_long)
void require_delegation_size(const DelegationRequest& request);
//失敗は AppError (cc_unreachable・cc_busy・cc_failed・cc_bad_payload・cc_project_unregistered・cc_prompt_too_long)
//  答えが届かなければ、同じ request_key で送り直す。失敗のとき may_exist が真なら、委託はできているかもしれない (同じ要求を送り直せば番号が分かる)
Delegation submit_delegation(const net::ServiceCalls& calls, const DelegationRequest& request, bool& may_exist);
//番号から状態。Concordia に無い番号は入らない。失敗は submit_delegation と同じ
std::map<std::string, std::string> read_delegations(const net::ServiceCalls& calls, const std::vector<std::string>& ids);

}
