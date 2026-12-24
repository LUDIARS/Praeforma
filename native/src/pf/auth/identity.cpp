// Domain: project-access
#include "pf/auth/identity.hpp"

#include <stdexcept>
#include <utility>

#include "lapilli/text.hpp"
#include "pf/http/app_error.hpp"

namespace pf::auth {

namespace {
thread_local const Identity* t_identity = nullptr;
}

const Identity& local_identity() {
	static const Identity id{ "local-reviewer", "owner", "Local Reviewer", std::nullopt };
	return id;
}

const Identity& current_identity() {
	if (!t_identity) throw std::logic_error("auth identity missing");
	return *t_identity;
}

IdentityScope::IdentityScope(Identity identity) : identity_(std::move(identity)), previous_(t_identity) { t_identity = &identity_; }
IdentityScope::~IdentityScope() { t_identity = previous_; }

Identity authenticate(const std::string* authorization_header, const std::shared_ptr<TokenVerifier>& verifier, bool local_mode) {
	if (local_mode) return local_identity();
	//extractToken: "bearer " (大小を問わない) の後ろを trim する。空なら無いのと同じ
	std::string token;
	if (authorization_header && authorization_header->size() >= 7
		&& lapilli::text::ascii_lower(authorization_header->substr(0, 7)) == "bearer ") {
		token = lapilli::text::js_trim(authorization_header->substr(7));
	}
	if (token.empty()) throw http::AppError("unauthorized", 401);
	auto identity = verifier ? verifier->verify(token) : std::nullopt;
	if (!identity) throw http::AppError("invalid_token", 401);
	return std::move(*identity);
}

}
