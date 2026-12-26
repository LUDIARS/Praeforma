// Domain: project-access
#pragma once
//認証済みの利用者 (server/src/auth/paseto.ts の AuthIdentity) と、要求の間だけ有効な「今の利用者」
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace portus {
struct RequestContext;
}

namespace pf::auth {

struct Identity {
	std::string user_id;
	std::string role;
	std::optional<std::string> display_name;
	std::optional<std::string> project_key;
	//Cernere に登録したサービス。どの project も viewer として読める (メンバーの表は見ない)
	bool service = false;
};

//個人用モードの固定ローカル利用者 (index.ts の enableLocalAuth)。個人データは持たない
const Identity& local_identity();

//この要求の利用者 (getIdentity(c))。認証を通った API ハンドラと同じスレッドでだけ使える。無ければ std::logic_error
//  別スレッドへ仕事を渡すときは、値をコピーして渡し、渡した先で IdentityScope を張る
const Identity& current_identity();

//生存期間の間、このスレッドの current_identity() を identity にする
class IdentityScope {
public:
	explicit IdentityScope(Identity identity);
	~IdentityScope();
	IdentityScope(const IdentityScope&) = delete;
	IdentityScope& operator=(const IdentityScope&) = delete;

private:
	Identity identity_;
	const Identity* previous_;
};

//複数人モードの token の検証 (verifyPaseto)。通らなければ空。ワーカースレッドから同時に呼ばれる
class TokenVerifier {
public:
	virtual ~TokenVerifier() = default;
	virtual std::optional<Identity> verify(const std::string& token) = 0;
};

//requireAuth。verifier が空 = 個人用モード (固定の利用者)
//  Bearer が無ければ AppError 401 unauthorized、検証に通らなければ 401 invalid_token
Identity authenticate(const std::string* authorization_header, const std::shared_ptr<TokenVerifier>& verifier, bool local_mode);

}
