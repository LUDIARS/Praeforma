// Domain: service-link
#pragma once
//サービス間の接続の設定。PRAEFORMA_SERVICE_LINK_KEY が無ければ開かない
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "pf/config.hpp"

namespace pf::service_link {

struct LinkConfig {
	std::string service = "praeforma";	//Cernere の登録での自分の名前 (storage_slug)
	std::string private_key_pem;	//Ed25519。秘匿値。ログに出さない
	std::optional<std::uint16_t> port;	//別の PC から受ける wss の port。無ければ同じ PC からだけ受ける
	std::vector<std::string> cernere_keys;	//Cernere の公開鍵の指紋 (SHA-256 の小文字 hex)。鍵の入れ替えの間だけ 2 つ
	std::string cernere_url;	//Cernere が別の PC に居るときの wss://…。空なら同じ PC だけを探す
	bool concordia = false;	//Concordia への委託を、この接続で送る
	std::string concordia_url;	//Concordia が別の PC に居るときの wss://…。空なら同じ PC だけを探す
	std::string client_id;
	std::string client_secret;	//秘匿値。セッションを開くときだけ送る
};

//鍵が無ければ空。足りない・壊れた値があれば std::invalid_argument (値は文に入れない)
std::optional<LinkConfig> load_link_config(const EnvLookup& env, int http_port);

}
