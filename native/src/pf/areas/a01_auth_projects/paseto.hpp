// Domain: project-access
#pragma once
//Cernere が発行する PASETO v4.public の検証 (server/src/auth/paseto.ts)。署名と claim の検査は Portus を使う
#include <memory>

#include "pf/auth/identity.hpp"
#include "pf/config.hpp"
#include "pf/runtime/runtime.hpp"

namespace pf::auth {

//公開鍵を起動時と 6 時間ごとに取り直す検証器。取得に失敗しても、持っている鍵で検証を続ける
std::shared_ptr<TokenVerifier> make_cernere_verifier(const AppConfig& config, Runtime& runtime, const EnvLookup& env = process_env);

//検証済みの payload から利用者を作る。kind が user_for_project でない・sub が無ければ空
std::optional<Identity> identity_from_payload(const portus::Json& payload);

}
