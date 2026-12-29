// Domain: service-link
#pragma once
//サービス間の接続の試験の舞台。Cernere と相手のサービスは、同じプロセスの中に置いた代役。鍵はどれも、その場で作る使い捨て
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>

#include <celeritas/node.hpp>

#include "../check.hpp"
#include "pf/areas/a12_service_link/link.hpp"
#include "pf/areas/a12_service_link/link_config.hpp"
#include "pf/areas/a12_service_link/operations.hpp"
#include "portus/cbor.hpp"
#include "portus/crypto.hpp"
#include "portus/service_session.hpp"
#include "portus/tls_mutual.hpp"
#include "portus/util.hpp"

namespace link_test {

using pf::service_link::Code;
using portus::Json;
namespace sl = pf::service_link;

struct PkeyFree {
	void operator()(EVP_PKEY* p) const { EVP_PKEY_free(p); }
};
struct BioFree {
	void operator()(BIO* p) const { BIO_free_all(p); }
};
struct MdCtxFree {
	void operator()(EVP_MD_CTX* p) const { EVP_MD_CTX_free(p); }
};

struct KeyPair {
	std::unique_ptr<EVP_PKEY, PkeyFree> key{ EVP_PKEY_Q_keygen(nullptr, nullptr, "ED25519") };
	std::string pem, certificate, fingerprint;

	KeyPair() {
		const std::unique_ptr<BIO, BioFree> bio(BIO_new(BIO_s_mem()));
		PEM_write_bio_PrivateKey(bio.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr);
		pem.resize(static_cast<std::size_t>(BIO_pending(bio.get())));
		BIO_read(bio.get(), pem.data(), static_cast<int>(pem.size()));
		certificate = portus::tls_self_signed(pem);
		fingerprint = portus::tls_key_sha256(certificate).value();
	}
	std::string raw_public() const {
		std::string out(32, '\0');
		std::size_t size = out.size();
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): OpenSSL の C API へ渡すバイト型への読み替え (§C2.5)
		EVP_PKEY_get_raw_public_key(key.get(), reinterpret_cast<unsigned char*>(out.data()), &size);
		return out;
	}
	std::string sign(const std::string& message) const {
		const std::unique_ptr<EVP_MD_CTX, MdCtxFree> ctx(EVP_MD_CTX_new());
		std::string out(64, '\0');
		std::size_t size = out.size();
		EVP_DigestSignInit(ctx.get(), nullptr, nullptr, nullptr, key.get());
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): OpenSSL の C API へ渡すバイト型への読み替え (§C2.5)
		EVP_DigestSign(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &size, reinterpret_cast<const unsigned char*>(message.data()), message.size());
		return out;
	}
};

//PASETO v4.public。確かめる側 (Portus) と独立に組む
inline std::string paseto(const KeyPair& key, const Json& claims) {
	const auto le64 = [](std::uint64_t n) {
		std::string out;
		for (int i = 0; i < 8; ++i, n >>= 8) out.push_back(static_cast<char>(n & 0xFF));
		return out;
	};
	const std::string head = "v4.public.", message = claims.dump();
	const std::string pae = le64(4) + le64(head.size()) + head + le64(message.size()) + message + le64(0) + le64(0);
	return head + portus::base64url_encode(message + key.sign(pae));
}

inline std::string unique_name(const std::string& service) {
	static std::atomic<int> count{ 0 };
	unsigned char random[8];
	RAND_bytes(random, sizeof random);
	std::string out = service + "-" + std::to_string(++count) + "-";
	for (const unsigned char c : random) out += "0123456789abcdef"[c % 16];
	return out;
}

inline std::string encoded(const Json& value) { return portus::cbor_encode(value).bytes.value(); }

inline bool wait_until(const std::function<bool()>& done) {
	const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
	while (!done()) {
		if (std::chrono::steady_clock::now() > end) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return true;
}

//Cernere の代役: 登録の一覧を配り、資格を出す (Cernere spec/interface/service-link.md)
//Thread-safety: thread-safe (変わる値は mutex_ の中か atomic。作るのと消すのは 1 つのスレッドで行う)
class FakeCernere {
public:
	struct Peer {
		std::string key;
		bool inbound = true;
		std::vector<std::string> scopes;
	};

	explicit FakeCernere(std::string praeforma_key) : praeforma_key_(std::move(praeforma_key)) {
		celeritas::NodeOptions options;
		options.service = "cernere";
		options.local_name = name;
		options.identity = { .certificate_pem = key.certificate, .private_key_pem = key.pem };
		options.peer_check = [this](const celeritas::PeerKey& peer) { return peer.sha256 == praeforma_key_ ? std::optional<std::string>("praeforma") : std::nullopt; };
		options.verify = [](const celeritas::Credentials& c) -> std::optional<celeritas::Caller> {
			if (c.operation == 0x0501 && c.service_auth != "client:secret-for-tests") return std::nullopt;
			return celeritas::Caller{ .service = c.connected_service };
		};
		add(options, 0x0501, [this](const celeritas::Request&, const celeritas::Reply& reply) {
			const std::lock_guard lock(mutex_);
			reply.finish(encoded(Json::object({ { "session", "s-1" }, { "token", credential("praeforma", praeforma_key_, "cernere") }, { "expiresInMs", 900000 },
				{ "register", view() } })));
		});
		add(options, 0x0502, [this](const celeritas::Request& request, const celeritas::Reply& reply) {
			const std::string audience = request.params.at("audience").as_string();
			++issued;
			reply.finish(encoded(Json::object({ { "token", credential("praeforma", praeforma_key_, audience) + "#" + std::to_string(issued) }, { "expiresInMs", 900000 } })));
		});
		add(options, 0x0506, [this](const celeritas::Request& request, const celeritas::Reply& reply) {
			const std::lock_guard lock(mutex_);
			++checked;
			const std::string login = login_of(request.params.at("token").as_string());
			const bool valid = std::ranges::find(revoked_, login) == revoked_.end();
			reply.finish(encoded(valid ? Json::object({ { "valid", true }, { "watch", ++watch_ } }) : Json::object({ { "valid", false } })));
		});
		add(options, 0x0507, [this](const celeritas::Request& request, const celeritas::Reply& reply) {
			const std::lock_guard lock(mutex_);
			after_ = static_cast<std::size_t>(request.params.at("after").as_number());
			subject_wait_.emplace(reply);
			tell_revoked();
		});
		add(options, 0x0503, [this](const celeritas::Request& request, const celeritas::Reply& reply) {
			const std::lock_guard lock(mutex_);
			if (request.params.at("revision").as_string() != std::to_string(revision_)) reply.finish(encoded(Json::object({ { "register", view() } })));
			else waiting_.emplace(reply);
		});
		auto started = celeritas::Node::start(std::move(options));
		if (!started.node) throw std::runtime_error("the fake Cernere cannot start: " + started.detail);
		node_ = std::move(started.node);
		pulse_ = std::thread([this] { answer_waits(); });
	}
	~FakeCernere() {
		{
			const std::lock_guard lock(mutex_);
			stopping_ = true;
		}
		stopped_.notify_all();
		pulse_.join();
		node_->stop();
	}
	FakeCernere(const FakeCernere&) = delete;
	FakeCernere& operator=(const FakeCernere&) = delete;

	void put(const std::string& service, Peer peer) {
		const std::lock_guard lock(mutex_);
		peers_[service] = std::move(peer);
		++revision_;
		if (waiting_) waiting_->finish(encoded(Json::object({ { "register", view() } })));
		waiting_.reset();
	}
	void revoke(const std::string& login) {
		const std::lock_guard lock(mutex_);
		revoked_.push_back(login);
		tell_revoked();
	}
	//service のログイン login の利用者 user が、praeforma の actions を委ねた証明
	std::string proof(const std::string& service, const std::string& key_sha256, const std::string& user, const std::string& login, std::vector<std::string> actions,
		std::int64_t lasts_ms = 300000) const {
		Json names = Json::array();
		for (auto& action : actions) names.push_back(std::move(action));
		return paseto(key, Json::object({ { "kind", "user_for_service" }, { "sub", user }, { "aud", "praeforma" }, { "act", service }, { "actions", names }, { "login", login },
			{ "cnf", Json::object({ { "spki", key_sha256 } }) }, { "gen", 1 }, { "iat", from_now(-1000) }, { "exp", from_now(lasts_ms) } }));
	}
	//service が、その鍵の接続から audience を呼ぶための資格
	std::string credential(const std::string& service, const std::string& key_sha256, const std::string& audience, std::int64_t lasts_ms = 900000) const {
		return paseto(key, Json::object({ { "kind", "service" }, { "sub", service }, { "aud", audience }, { "cnf", Json::object({ { "spki", key_sha256 } }) },
			{ "gen", 1 }, { "iat", from_now(-1000) }, { "exp", from_now(lasts_ms) } }));
	}

	const KeyPair key;
	const std::string name = unique_name("cernere");
	std::atomic<int> issued{ 0 };	//ほかのサービスを呼ぶ資格を出した回数
	std::atomic<int> checked{ 0 };	//利用者の証明を聞かれた回数

private:
	template <class Handler>
	static void add(celeritas::NodeOptions& options, std::uint16_t number, Handler handler) {
		celeritas::Operation operation;
		operation.number = number;
		operation.contract_versions = { portus::kServiceLinkVersion };
		operation.errors = { .version_unsupported = 0x0501, .unauthenticated = 0x0502, .busy = 0x0506, .unavailable = 0x0507 };
		operation.handle = [handler](celeritas::Request&& request, const celeritas::Reply& reply) { handler(request, reply); };
		options.operations.push_back(std::move(operation));
	}
	static std::string from_now(std::int64_t shift) {
		return portus::iso_time(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count() + shift);
	}
	static std::string login_of(const std::string& token) {
		std::string signed_part;
		CHECK(portus::base64url_decode_strict(std::string_view(token).substr(std::string_view("v4.public.").size()), signed_part));
		return Json::parse(signed_part.substr(0, signed_part.size() - 64)).at("login").as_string();
	}
	//まだ知らせていない失効があれば、待っている要求に答える。mutex_ の中で呼ぶ
	void tell_revoked() {
		if (!subject_wait_ || revoked_.size() <= after_) return;
		Json logins = Json::array();
		for (std::size_t i = after_; i < revoked_.size(); ++i) logins.push_back(revoked_[i]);
		subject_wait_->finish(encoded(Json::object({ { "seq", static_cast<std::int64_t>(revoked_.size()) }, { "revoked", logins } })));
		subject_wait_.reset();
	}
	//変わりが無くても、待ちの上限 (10 秒) より前に答える
	void answer_waits() {
		std::unique_lock lock(mutex_);
		while (!stopped_.wait_for(lock, std::chrono::seconds(3), [this] { return stopping_; })) {
			if (waiting_) waiting_->finish(encoded(Json::object()));
			waiting_.reset();
			if (subject_wait_) subject_wait_->finish(encoded(Json::object({ { "seq", static_cast<std::int64_t>(after_) }, { "revoked", Json::array() } })));
			subject_wait_.reset();
		}
	}
	Json view() const {	//mutex_ の中で呼ぶ
		Json peers = Json::array();
		for (const auto& [service, peer] : peers_) {
			Json scopes = Json::array();
			for (const auto& scope : peer.scopes) scopes.push_back(scope);
			peers.push_back(Json::object({ { "service", service }, { "keys", Json::array({ peer.key }) }, { "generation", 1 }, { "inbound", peer.inbound },
				{ "outbound", true }, { "scopes", scopes } }));
		}
		return Json::object({ { "revision", std::to_string(revision_) },
			{ "signingKeys", Json::array({ Json::object({ { "kid", "v1" }, { "publicKey", portus::base64_encode(key.raw_public()) } }) }) }, { "peers", peers } });
	}

	std::string praeforma_key_;
	std::mutex mutex_;
	std::map<std::string, Peer> peers_;
	int revision_ = 1;
	std::optional<celeritas::Reply> waiting_;
	std::optional<celeritas::Reply> subject_wait_;
	std::vector<std::string> revoked_;
	std::size_t after_ = 0;
	std::int64_t watch_ = 0;
	std::unique_ptr<celeritas::Node> node_;
	std::condition_variable stopped_;
	bool stopping_ = false;
	std::thread pulse_;
};

//Praeforma を呼ぶサービスの代役
class Caller {
public:
	Caller(std::string service, const std::string& praeforma_key, const std::string& praeforma_name, std::uint16_t remote_port = 0) : service_(std::move(service)) {
		celeritas::NodeOptions options;
		options.service = service_;
		options.local = false;
		options.identity = { .certificate_pem = key.certificate, .private_key_pem = key.pem };
		options.peer_check = [praeforma_key](const celeritas::PeerKey& peer) { return peer.sha256 == praeforma_key ? std::optional<std::string>("praeforma") : std::nullopt; };
		auto started = celeritas::Node::start(std::move(options));
		if (!started.node) throw std::runtime_error("the test caller cannot start: " + started.detail);
		node_ = std::move(started.node);
		celeritas::PeerAddress address{ .service = "praeforma", .local_name = praeforma_name, .url = {} };
		if (remote_port != 0) {
			address.local = false;
			address.url = "wss://127.0.0.1:" + std::to_string(remote_port);
		}
		static_cast<void>(node_->peer(address));
	}
	~Caller() { node_->stop(); }
	Caller(const Caller&) = delete;
	Caller& operator=(const Caller&) = delete;

	celeritas::Answer call(std::uint16_t operation, const std::string& token, const Json& params, std::uint16_t version = 1, const std::string& subject = "") const {
		return node_->peer({ .service = "praeforma" }).call({ .operation = operation, .contract_version = version, .service_auth = token, .subject_auth = subject,
			.params = encoded(params) }, std::chrono::seconds(60));
	}
	//断られた番号。答えたなら 0、つながらなければ -1
	int refusal(std::uint16_t operation, const std::string& token, const Json& params, std::uint16_t version = 1, const std::string& subject = "") const {
		const auto answer = call(operation, token, params, version, subject);
		return answer.refused ? answer.refused->code : answer.body ? 0 : -1;
	}

	celeritas::Peer praeforma() const { return node_->peer({ .service = "praeforma" }); }

	const KeyPair key;

private:
	std::string service_;
	std::unique_ptr<celeritas::Node> node_;
};

//Praeforma の受け口と、Cernere の代役
struct Stage {
	KeyPair own;
	FakeCernere cernere{ own.fingerprint };
	std::string name = unique_name("praeforma");
	std::string concordia_name = unique_name("concordia");
	pf::http::AppContext app;
	std::unique_ptr<sl::ServiceLink> link;

	explicit Stage(std::shared_ptr<pf::db::Pool> pool = {}) {
		app.config.local_mode = true;
		app.db.ok = pool != nullptr;
		app.pool = std::move(pool);
	}
	sl::LinkConfig config;	//書き込みを受けるかどうかだけを、open の前に決める
	void open(std::optional<std::uint16_t> port = std::nullopt) {
		config.private_key_pem = own.pem;
		config.cernere_keys = { cernere.key.fingerprint };
		config.client_id = "client";
		config.client_secret = "secret-for-tests";
		config.port = port;
		config.concordia = true;
		link = std::make_unique<sl::ServiceLink>(app, config, sl::LocalNames{ .own = name, .cernere = cernere.name, .concordia = concordia_name, .address = "127.0.0.1" });
		CHECK(wait_until([&] { return link->connected(); }));
	}
	//service を登録する。一覧が届くまで待つのは、呼ぶ側 (つながるまで繰り返す)
	std::unique_ptr<Caller> caller(const std::string& service, std::vector<std::string> scopes = { sl::kReadScope }, bool inbound = true) {
		auto out = std::make_unique<Caller>(service, own.fingerprint, name, link->remote_port());
		cernere.put(service, { .key = out->key.fingerprint, .inbound = inbound, .scopes = std::move(scopes) });
		return out;
	}
	std::string token(const std::string& service, const Caller& caller) const { return cernere.credential(service, caller.key.fingerprint, "praeforma"); }
};

constexpr int code(Code c) { return static_cast<int>(c); }

}
