// Domain: project-access
#include "pf/areas/a01_auth_projects/paseto.hpp"

#include <chrono>
#include <cstdio>
#include <stdexcept>

#include "pf/net/outbound.hpp"
#include "portus/paseto.hpp"
#include "portus/paseto_refresh.hpp"

namespace pf::auth {

namespace {

constexpr auto refresh_interval = std::chrono::hours(6);

std::optional<std::string> text(const portus::Json& payload, const char* key) {
	const portus::Json* value = payload.find(key);
	return value && value->is_string() ? std::optional(value->as_string()) : std::nullopt;
}

class CernereVerifier : public TokenVerifier {
public:
	CernereVerifier(const std::string& base_url, const std::string& audience, Runtime& runtime)
		: refresher_(runtime.loop(), runtime.pool(), ring_,
			[url = base_url + "/.well-known/cernere-public-key"] {
				const auto res = net::request(url);
				if (!res.ok()) throw std::runtime_error("fetch failed: " + std::to_string(res.status));
				return portus::Json::parse(res.body);
			},
			refresh_interval, report) {
		//audience が空文字なら照合しない (paseto.ts の `audience || undefined`)
		if (!audience.empty()) options_.audience = audience;
	}
	void start() { refresher_.start(); }
	void stop() { refresher_.stop(); }

	std::optional<Identity> verify(const std::string& token) override {
		const auto verified = ring_.verify_any(token, options_);
		if (!verified) return std::nullopt;
		return identity_from_payload(verified->payload);
	}

private:
	static void report(const portus::PasetoRefreshReport& result) {
		for (const auto& key : result.skipped) {
			std::fprintf(stderr, "[paseto] skipped kid=%s length=%zu\n", key.kid.c_str(), key.decoded_length);
		}
		if (result.ok) std::printf("[paseto] public keys refreshed: +%zu total=%zu\n", result.merged.added + result.merged.replaced, result.total);
		else std::fprintf(stderr, "[paseto] refresh failed: %s (cache=%zu)\n", result.error.c_str(), result.total);
	}

	portus::PasetoVerifyOptions options_;
	portus::PasetoKeyRing ring_;	//refresher_ より長く生きる
	portus::PasetoKeyRefresher refresher_;
};

}

std::optional<Identity> identity_from_payload(const portus::Json& payload) {
	const auto kind = text(payload, "kind");
	if (kind != "user_for_project") {
		std::fprintf(stderr, "[paseto] rejected: unexpected kind\n");
		return std::nullopt;
	}
	const auto user_id = text(payload, "sub");
	if (!user_id || user_id->empty()) return std::nullopt;
	return Identity{ *user_id, text(payload, "role").value_or("general"), text(payload, "displayName"), text(payload, "projectKey") };
}

std::shared_ptr<TokenVerifier> make_cernere_verifier(const AppConfig& config, Runtime& runtime, const EnvLookup& env) {
	auto verifier = std::make_shared<CernereVerifier>(env("CERNERE_BASE_URL").value_or("http://localhost:8080"), config.public_url, runtime);
	runtime.on_stop([verifier] { verifier->stop(); });
	verifier->start();
	return verifier;
}

}
