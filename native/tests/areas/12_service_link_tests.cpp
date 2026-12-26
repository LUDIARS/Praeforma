// Domain: service-link
//サービス間の接続の受け口。Cernere と相手のサービスは、同じプロセスの中に置いた代役。鍵はどれも、その場で作る使い捨て
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>

#include <celeritas/node.hpp>

#include "../check.hpp"
#include "../test_db.hpp"
#include "lapilli/json.hpp"
#include "pf/areas/a12_service_link/link.hpp"
#include "pf/areas/a12_service_link/link_config.hpp"
#include "pf/areas/a12_service_link/operations.hpp"
#include "portus/cbor.hpp"
#include "portus/crypto.hpp"
#include "portus/event_loop.hpp"
#include "portus/net.hpp"
#include "portus/service_session.hpp"
#include "portus/tls_mutual.hpp"
#include "portus/util.hpp"

using namespace std::chrono_literals;
using pf::service_link::Code;
using portus::Json;
namespace sl = pf::service_link;

namespace {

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
std::string paseto(const KeyPair& key, const Json& claims) {
	const auto le64 = [](std::uint64_t n) {
		std::string out;
		for (int i = 0; i < 8; ++i, n >>= 8) out.push_back(static_cast<char>(n & 0xFF));
		return out;
	};
	const std::string head = "v4.public.", message = claims.dump();
	const std::string pae = le64(4) + le64(head.size()) + head + le64(message.size()) + message + le64(0) + le64(0);
	return head + portus::base64url_encode(message + key.sign(pae));
}

std::string unique_name(const std::string& service) {
	static std::atomic<int> count{ 0 };
	unsigned char random[8];
	RAND_bytes(random, sizeof random);
	std::string out = service + "-" + std::to_string(++count) + "-";
	for (const unsigned char c : random) out += "0123456789abcdef"[c % 16];
	return out;
}

std::string encoded(const Json& value) { return portus::cbor_encode(value).bytes.value(); }

bool wait_until(const std::function<bool()>& done) {
	const auto end = std::chrono::steady_clock::now() + 60s;
	while (!done()) {
		if (std::chrono::steady_clock::now() > end) return false;
		std::this_thread::sleep_for(5ms);
	}
	return true;
}

//Cernere の代役: 登録の一覧を配り、資格を出す (Cernere spec/interface/service-link.md)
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
	}
	~FakeCernere() { node_->stop(); }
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
			.params = encoded(params) }, 60s);
	}
	//断られた番号。答えたなら 0、つながらなければ -1
	int refusal(std::uint16_t operation, const std::string& token, const Json& params, std::uint16_t version = 1, const std::string& subject = "") const {
		const auto answer = call(operation, token, params, version, subject);
		return answer.refused ? answer.refused->code : answer.body ? 0 : -1;
	}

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

pf::EnvLookup environment(std::map<std::string, std::string> values) {
	return [values = std::move(values)](const std::string& name) -> std::optional<std::string> {
		const auto it = values.find(name);
		return it == values.end() ? std::nullopt : std::optional<std::string>(it->second);
	};
}

}

TEST_CASE("設定: 鍵が無ければ開かず、足りない・壊れた値では起動を止める") {
	const std::string p = "PRAEFORMA_SERVICE_LINK_";
	const std::map<std::string, std::string> good = { { p + "KEY", "a\\nb" }, { p + "CERNERE_KEYS", std::string(64, 'a') + ", " + std::string(64, 'b') },
		{ p + "CLIENT_ID", "id" }, { p + "CLIENT_SECRET", "secret" }, { p + "PORT", "18890" }, { p + "CERNERE_URL", "wss://cernere.example:7443" },
		{ p + "CONCORDIA", "1" }, { p + "CONCORDIA_URL", "wss://concordia.example:7443" }, { p + "WRITES", "1" }, { p + "OWNER", "user-1" } };
	const auto load = [](const std::map<std::string, std::string>& values) { return sl::load_link_config(environment(values), 8889, true); };
	CHECK(!load({}));
	const auto config = load(good);
	CHECK(config.has_value());
	if (config) {
		CHECK_EQ(config->service, std::string("praeforma"));
		CHECK_EQ(config->private_key_pem, std::string("a\nb"));
		CHECK_EQ(config->cernere_keys.size(), std::size_t{ 2 });
		CHECK_EQ(config->port.value_or(0), 18890);
		CHECK(config->concordia);
		CHECK(config->writes);
		CHECK_EQ(config->owner, std::string("user-1"));
	}
	//Concordia への委託は、頼まれたときだけ
	auto without = good;
	without.erase(p + "CONCORDIA");
	CHECK_THROWS(load(without));	//URL だけ残っている
	without.erase(p + "CONCORDIA_URL");
	CHECK(!load(without)->concordia);
	//持ち主は、個人用モードで書き込みを受けるときだけ
	CHECK_THROWS(sl::load_link_config(environment(good), 8889, false));
	auto reads_only = good;
	reads_only.erase(p + "WRITES");
	CHECK_THROWS(load(reads_only));
	reads_only.erase(p + "OWNER");
	CHECK(!load(reads_only)->writes);
	for (const char* name : { "KEY", "CERNERE_KEYS", "CLIENT_ID", "CLIENT_SECRET" }) {
		auto missing = good;
		missing.erase(p + name);
		CHECK_THROWS(load(missing));
	}
	const std::vector<std::pair<std::string, std::string>> broken = { { "PORT", "0" }, { "PORT", "8889" }, { "PORT", "70000" }, { "PORT", "80x" },
		{ "CERNERE_KEYS", "abc" }, { "CERNERE_KEYS", std::string(64, 'A') }, { "CERNERE_KEYS", std::string(64, 'a') + "," }, { "CERNERE_URL", "ws://cernere.example" },
		{ "CONCORDIA_URL", "http://concordia.example" }, { "CONCORDIA", "yes" }, { "WRITES", "0" } };
	for (const auto& [name, value] : broken) {
		auto values = good;
		values[p + name] = value;
		CHECK_THROWS(load(values));
	}
}

TEST_CASE("要求の項目: 知らない key、型の違い、必須の抜けを断る") {
	const auto& spec_list = *std::ranges::find(sl::service_operations(), std::string_view("spec.list"), &sl::ServiceOperation::name);
	const auto refused = [&](const Json& params) {
		try {
			sl::check_params(spec_list, params);
			return false;
		} catch (const sl::Refused& e) {
			return e.code == Code::invalid_argument;
		}
	};
	CHECK(!refused(Json::object({ { "project", "p" } })));
	CHECK(!refused(Json::object({ { "project", "p" }, { "limit", 10 }, { "offset", 0 }, { "status", "draft" } })));
	CHECK(refused(Json::object()));
	CHECK(refused(Json::object({ { "project", "" } })));
	CHECK(refused(Json::object({ { "project", 1 } })));
	CHECK(refused(Json::object({ { "project", std::string(257, 'a') } })));
	CHECK(refused(Json::object({ { "project", "p" }, { "limit", "10" } })));
	CHECK(refused(Json::object({ { "project", "p" }, { "limit", -1 } })));
	CHECK(refused(Json::object({ { "project", "p" }, { "pid", "p" } })));
}

TEST_CASE("相手の確かめ: 登録した鍵、自分宛ての資格、呼んでよい向き、権限がそろったときだけ読める") {
	Stage stage;
	stage.open();
	CHECK_EQ(stage.link->key_sha256(), stage.own.fingerprint);
	CHECK_EQ(stage.link->remote_port(), 0);
	const Json params = Json::object({ { "project", "p" } });

	//DB が無いので、確かめを全部通った要求は unavailable になる
	const auto actio = stage.caller("actio");
	const std::string token = stage.token("actio", *actio);
	CHECK(wait_until([&] { return actio->refusal(0x0602, token, params) == code(Code::unavailable); }));
	CHECK(!actio->call(0x0602, token, params).refused->retryable);
	CHECK_EQ(actio->refusal(0x0602, token, params, 2), code(Code::version_unsupported));
	CHECK_EQ(actio->refusal(0x0602, token, Json::object()), code(Code::invalid_argument));
	CHECK_EQ(actio->refusal(0x06ff, token, params), 0x0002);

	const int denied = code(Code::unauthenticated);
	CHECK_EQ(actio->refusal(0x0602, "", params), denied);
	CHECK_EQ(actio->refusal(0x0602, token + "x", params), denied);
	CHECK_EQ(actio->refusal(0x0602, token, params, 1, "a-user"), denied);
	CHECK_EQ(actio->refusal(0x0602, stage.cernere.credential("actio", actio->key.fingerprint, "genius"), params), denied);
	CHECK_EQ(actio->refusal(0x0602, stage.cernere.credential("concordia", actio->key.fingerprint, "praeforma"), params), denied);
	CHECK_EQ(actio->refusal(0x0602, stage.cernere.credential("actio", stage.own.fingerprint, "praeforma"), params), denied);
	CHECK_EQ(actio->refusal(0x0602, stage.cernere.credential("actio", actio->key.fingerprint, "praeforma", -1000), params), denied);

	const auto genius = stage.caller("genius", { "other:read" });
	const std::string genius_token = stage.token("genius", *genius);
	CHECK(wait_until([&] { return genius->refusal(0x0602, genius_token, params) == code(Code::forbidden); }));

	//Praeforma から呼ぶだけの相手。つながるが、要求は断る
	const auto anatomia = stage.caller("anatomia", { sl::kReadScope }, false);
	const std::string anatomia_token = stage.token("anatomia", *anatomia);
	CHECK(wait_until([&] { return anatomia->refusal(0x0602, anatomia_token, params) == denied; }));

	//登録していない相手とは、接続が成り立たない
	const Caller stranger("stranger", stage.own.fingerprint, stage.name);
	CHECK_EQ(stranger.refusal(0x0602, stage.token("stranger", stranger), params), -1);

	//権限を外すと、張ってある接続のまま断る
	stage.cernere.put("actio", { .key = actio->key.fingerprint, .inbound = true, .scopes = {} });
	CHECK(wait_until([&] { return actio->refusal(0x0602, token, params) == code(Code::forbidden); }));
}

TEST_CASE("利用者の証明: 書き込みは、証明と権限と本人がそろったときだけ動く") {
	const Json params = Json::object({ { "project", "p" }, { "content", "断片" }, { "sourceEventId", "x" } });
	const std::string create = "spec.fragment.create";
	const int denied = code(Code::unauthenticated);
	{	//頼まれなければ、書き込みの口は無い
		Stage closed;
		closed.open();
		const auto actio = closed.caller("actio", { sl::kReadScope, sl::kWriteScope });
		const std::string token = closed.token("actio", *actio);
		CHECK(wait_until([&] { return actio->refusal(0x0602, token, Json::object({ { "project", "p" } })) == code(Code::unavailable); }));
		CHECK_EQ(actio->refusal(0x0609, token, params, 1, closed.cernere.proof("actio", actio->key.fingerprint, "u", "l", { create })), 0x0002);
	}
	Stage stage;
	stage.config.writes = true;
	stage.config.owner = "owner";
	stage.open();
	const auto actio = stage.caller("actio", { sl::kReadScope, sl::kWriteScope });
	const std::string token = stage.token("actio", *actio);
	const auto proof = [&](const std::string& user, const std::string& login, const std::string& action, std::int64_t lasts = 300000) {
		return stage.cernere.proof("actio", actio->key.fingerprint, user, login, { action }, lasts);
	};
	//DB が無いので、確かめを全部通った要求は unavailable になる
	CHECK(wait_until([&] { return actio->refusal(0x0609, token, params, 1, proof("owner", "l1", create)) == code(Code::unavailable); }));
	const int asked = stage.cernere.checked;
	CHECK_EQ(actio->refusal(0x0609, token, params, 1, proof("owner", "l1", create)), code(Code::unavailable));
	CHECK_EQ(stage.cernere.checked.load(), asked);	//同じログインは、もう聞かない

	CHECK_EQ(actio->refusal(0x0609, token, params), denied);	//証明が無い
	CHECK_EQ(actio->refusal(0x0602, token, Json::object({ { "project", "p" } }), 1, proof("owner", "l1", "project.read")), denied);	//読み取りには付けない
	CHECK_EQ(actio->refusal(0x0609, "", params, 1, proof("owner", "l1", create)), denied);
	CHECK_EQ(actio->refusal(0x0609, token, params, 1, proof("owner", "l1", "revision.task.update")), denied);
	CHECK_EQ(actio->refusal(0x0609, token, params, 1, proof("owner", "l1", create, -1000)), denied);
	CHECK_EQ(actio->refusal(0x0609, token, params, 1, stage.cernere.proof("concordia", actio->key.fingerprint, "owner", "l1", { create })), denied);
	CHECK_EQ(actio->refusal(0x0609, token, params, 1, stage.cernere.proof("actio", stage.own.fingerprint, "owner", "l1", { create })), denied);
	CHECK_EQ(actio->refusal(0x0609, token, Json::object({ { "project", "p" }, { "source", "cc" } }), 1, proof("owner", "l1", create)), code(Code::invalid_argument));
	//個人用モードでは、設定した本人だけ
	CHECK_EQ(actio->refusal(0x0609, token, params, 1, proof("another", "l2", create)), code(Code::forbidden));

	//ログアウトすると、期限の内の証明も断る
	stage.cernere.revoke("l1");
	CHECK(wait_until([&] { return actio->refusal(0x0609, token, params, 1, proof("owner", "l1", create)) == denied; }));
	CHECK_EQ(actio->refusal(0x0609, token, params, 1, proof("owner", "l3", create)), code(Code::unavailable));

	//読む権限だけの相手
	stage.cernere.put("actio", { .key = actio->key.fingerprint, .inbound = true, .scopes = { sl::kReadScope } });
	CHECK(wait_until([&] { return actio->refusal(0x0609, token, params, 1, proof("owner", "l3", create)) == code(Code::forbidden); }));

	//本人を設定しなければ、だれでも断る
	stage.link.reset();
	stage.config.owner.clear();
	stage.open();
	stage.cernere.put("actio", { .key = actio->key.fingerprint, .inbound = true, .scopes = { sl::kWriteScope } });
	CHECK(wait_until([&] { return actio->refusal(0x0609, token, params, 1, proof("owner", "l4", create)) == code(Code::forbidden); }));
}

TEST_CASE("ほかのサービスを呼ぶ: 資格を付けて送り、断られた資格は一度だけ取り直す") {
	Stage stage;
	stage.open();
	const pf::net::ServiceRequest request{ .service = "concordia", .operation = 0x0c03, .contract_version = 1, .unauthenticated = 0x0c02,
		.params = Json::object({ { "ids", Json::array({ "d1" }) } }), .wait = std::chrono::seconds(60) };
	//登録に無い相手には、資格を取りに行かない
	const auto unknown = stage.link->call(request);
	CHECK(!unknown.body && !unknown.refused && !unknown.reason.empty());
	CHECK_EQ(stage.cernere.issued.load(), 0);

	const KeyPair key;
	std::atomic<int> refused_until{ 1 };
	celeritas::NodeOptions options;
	options.service = "concordia";
	options.local_name = stage.concordia_name;
	options.identity = { .certificate_pem = key.certificate, .private_key_pem = key.pem };
	options.peer_check = [own = stage.own.fingerprint](const celeritas::PeerKey& peer) { return peer.sha256 == own ? std::optional<std::string>("praeforma") : std::nullopt; };
	options.verify = [&refused_until](const celeritas::Credentials& c) -> std::optional<celeritas::Caller> {
		if (std::stoi(c.service_auth.substr(c.service_auth.find('#') + 1)) <= refused_until) return std::nullopt;
		return celeritas::Caller{ .service = c.connected_service, .subject = {} };
	};
	celeritas::Operation read;
	read.number = 0x0c03;
	read.contract_versions = { 1 };
	read.errors = { .version_unsupported = 0x0c01, .unauthenticated = 0x0c02, .busy = 0x0c05, .unavailable = 0x0c06 };
	read.handle = [](celeritas::Request&& got, const celeritas::Reply& reply) { reply.finish(encoded(Json::object({ { "missing", got.params.at("ids") } }))); };
	options.operations.push_back(std::move(read));
	const auto concordia = celeritas::Node::start(std::move(options));
	CHECK(concordia.node != nullptr);
	stage.cernere.put("concordia", { .key = key.fingerprint, .inbound = false, .scopes = {} });

	pf::net::ServiceAnswer answer;
	CHECK(wait_until([&] {
		answer = stage.link->call(request);
		return answer.body.has_value();
	}));
	CHECK_EQ(answer.body->at("missing").items().at(0).as_string(), std::string("d1"));
	CHECK_EQ(stage.cernere.issued.load(), 2);
	refused_until = 1000;	//取り直しても断られるなら、その答えを返す
	answer = stage.link->call(request);
	CHECK(answer.refused && answer.refused->code == 0x0c02);
	CHECK_EQ(stage.cernere.issued.load(), 3);
	stage.link->stop();
	CHECK(!stage.link->call(request).body);
	concordia.node->stop();
}

TEST_CASE("起動: 鍵が Ed25519 でない、名前が使用中なら始めない。Cernere が居なくても始まる") {
	Stage stage;
	sl::LinkConfig config;
	config.private_key_pem = "not a key";
	config.cernere_keys = { stage.cernere.key.fingerprint };
	config.client_id = "client";
	config.client_secret = "secret-for-tests";
	const sl::LocalNames nowhere{ .own = stage.name, .cernere = unique_name("nobody"), .concordia = {} };
	CHECK_THROWS(sl::ServiceLink(stage.app, config, nowhere));
	config.private_key_pem = stage.own.pem;
	const sl::ServiceLink alone(stage.app, config, nowhere);
	CHECK(!alone.connected());
	CHECK_THROWS(sl::ServiceLink(stage.app, config, nowhere));
}

DB_TEST_CASE("読み取り: 同じ名前の HTTP の口と同じ答えになる。小数だけは文字列で届く") {
	db.exec("INSERT INTO projects (id, name, org_id, owner_user_id, deleted_at) VALUES ('sl-a', 'リンク', 'org', 'someone', NULL), ('sl-gone', '消した', 'org', 'someone', now())");
	db.exec("INSERT INTO project_members (id, project_id, user_id, role) VALUES ('sl-m', 'sl-a', 'local-reviewer', 'viewer')");
	db.exec("INSERT INTO specs (id, project_id, code, title, created_by, status, measurements, contracts) VALUES "
		"('sl-s1', 'sl-a', 'S-1', '一つ目', 'someone', 'draft', '[{\"id\":\"m\",\"subject\":\"\",\"metric\":\"x\",\"unit\":\"s\",\"method\":\"\",\"period\":\"\",\"target\":\"\","
		"\"observed\":{\"value\":0.5,\"unit\":\"s\",\"observedAt\":null,\"ref\":\"r\"}}]', "
		"'[{\"id\":\"c\",\"subject\":\"\",\"condition\":\"\",\"judgement\":\"\",\"reward\":{\"content\":\"\",\"amount\":3,\"unit\":null},\"grantTiming\":\"\",\"exceptions\":\"\"}]'), "
		"('sl-s2', 'sl-a', 'S-2', '二つ目', 'someone', 'approved', '[]', '[]')");
	db.exec("INSERT INTO spec_fragments (id, project_id, content, source, source_event_id, created_by) VALUES ('sl-f', 'sl-a', '断片', 'pf', 'e1', 'someone')");
	db.exec("INSERT INTO spec_revision_tasks (id, project_id, source, source_event_id, title, app, payload, payload_sha256, annotation_count, created_by, created_at, updated_at) VALUES "
		"('sl-t', 'sl-a', 'pf', 'e2', '直す', '{\"name\":\"a\"}', '{}', 'x', 1, 'someone', '2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')");
	db.exec("UPDATE projects SET ux_goal = '迷わない' WHERE id = 'sl-a'");

	Stage stage(std::make_shared<pf::db::Pool>(pf_test::database_url()));
	portus::LoopThread loop;
	portus::HttpServer server(loop.loop(), pf::http::make_server_options(stage.app));
	const int port = server.listen(0);
	const auto http = [&](const std::string& path) {
		portus::FetchRequest request;
		request.timeout_ms = 60000;
		return Json::parse(portus::fetch("http://127.0.0.1:" + std::to_string(port) + path, request).body);
	};

	for (const bool remote : { false, true }) {
		stage.link.reset();
		if (remote) {
			//空いている port を一つ借りてから渡す (設定では 0 を受けない)
			portus::HttpServer probe(loop.loop(), portus::HttpServerOptions());
			const int free_port = probe.listen(0);
			probe.close();
			stage.open(static_cast<std::uint16_t>(free_port));
			CHECK_EQ(stage.link->remote_port(), free_port);
		} else {
			stage.open();
		}
		const auto actio = stage.caller("actio");
		const std::string token = stage.token("actio", *actio);
		const auto read = [&](std::uint16_t operation, const Json& params) {
			auto answer = actio->call(operation, token, params);
			if (answer.refused) return Json("refused " + std::to_string(answer.refused->code) + " " + answer.refused->message);
			return answer.body.value_or(Json("lost"));
		};
		const auto same = [&](std::uint16_t operation, const Json& params, const std::string& path) {
			CHECK_EQ(portus::cbor_encode(read(operation, params)).bytes.value_or("?"), portus::cbor_encode(http(path)).bytes.value_or("!"));
		};
		const Json project = Json::object({ { "project", "sl-a" } });
		CHECK(wait_until([&] { return read(0x0602, project).is_object(); }));
		same(0x0602, project, "/api/projects/sl-a");
		same(0x0603, Json::object({ { "project", "sl-a" }, { "status", "approved" }, { "limit", 1 } }), "/api/projects/sl-a/specs?status=approved&limit=1");
		same(0x0604, Json::object({ { "project", "sl-a" }, { "spec", "sl-s2" } }), "/api/projects/sl-a/specs/sl-s2");
		same(0x0605, Json::object({ { "project", "sl-a" }, { "disposition", "pending" } }), "/api/projects/sl-a/spec-fragments?disposition=pending");
		same(0x0606, project, "/api/projects/sl-a/ux-goal");
		same(0x0607, Json::object({ { "project", "sl-a" }, { "status", "open" } }), "/api/projects/sl-a/revision-tasks?status=open");

		//メンバーかどうかに関係なく、消していない project を読む
		std::set<std::string> projects;
		const Json found = read(0x0601, Json::object({ { "q", "リンク" } }));
		for (const Json& item : found.at("items").items()) projects.insert(item.at("id").as_string());
		CHECK(projects == std::set<std::string>{ "sl-a" });
		CHECK_EQ(read(0x0601, Json::object({ { "q", "消した" } })).at("total").as_number(-1), 0);

		//仕様の小数になり得る値は、整数でも文字列
		const Json spec = read(0x0604, Json::object({ { "project", "sl-a" }, { "spec", "sl-s1" } })).at("spec");
		CHECK_EQ(spec.at("measurements").items().at(0).at("observed").at("value").as_string(), std::string("0.5"));
		CHECK_EQ(spec.at("contracts").items().at(0).at("reward").at("amount").as_string(), std::string("3"));
		const Json listed = read(0x0603, project);
		CHECK_EQ(listed.at("items").items().size(), std::size_t{ 2 });
		CHECK_EQ(listed.dump().find("0.5,"), std::string::npos);

		const std::string forbidden = "refused " + std::to_string(code(Code::forbidden)) + " role_required";
		CHECK_EQ(read(0x0602, Json::object({ { "project", "sl-gone" } })).as_string(), forbidden);
		CHECK_EQ(read(0x0602, Json::object({ { "project", "nothing" } })).as_string(), forbidden);
		CHECK_EQ(read(0x0604, Json::object({ { "project", "sl-a" }, { "spec", "none" } })).as_string(), "refused " + std::to_string(code(Code::not_found)) + " not_found");
		CHECK_EQ(read(0x0605, Json::object({ { "project", "sl-a" }, { "disposition", "x" } })).as_string(),
			"refused " + std::to_string(code(Code::invalid_argument)) + " invalid_disposition");
		CHECK_EQ(read(0x0604, Json::object({ { "project", "sl-a" }, { "spec", std::string("a\0b", 3) } })).as_string().substr(0, 12),
			"refused " + std::to_string(code(Code::invalid_argument)));
	}

	//フレームに収まらない答えは、行を減らすように断る
	stage.link.reset();
	stage.open();
	const auto actio = stage.caller("actio");
	const std::string token = stage.token("actio", *actio);
	db.exec("UPDATE specs SET description = repeat('a', 600000) WHERE project_id = 'sl-a'");
	CHECK(wait_until([&] { return actio->refusal(0x0603, token, Json::object({ { "project", "sl-a" } })) == code(Code::result_too_large); }));
	CHECK_EQ(actio->refusal(0x0603, token, Json::object({ { "project", "sl-a" }, { "limit", 1 } })), 0);

	server.close();
}

DB_TEST_CASE("書き込み: 同じ名前の HTTP の口と同じ決まりで、証明の利用者として書く") {
	db.exec("INSERT INTO projects (id, name, org_id, owner_user_id) VALUES ('p', '試し', 'org', 'u')");
	db.exec("INSERT INTO project_members (id, project_id, user_id, role) VALUES ('m1', 'p', 'local-reviewer', 'owner'), ('m2', 'p', 'planner', 'planner'), ('m3', 'p', 'viewer', 'viewer')");
	db.exec("INSERT INTO spec_revision_tasks (id, project_id, source, source_event_id, title, app, payload, payload_sha256, annotation_count, created_by, created_at, updated_at) VALUES "
		"('t', 'p', 'pf', 'e', '直す', '{\"name\":\"a\"}', '{}', 'x', 1, 'u', '2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')");

	Stage stage(std::make_shared<pf::db::Pool>(pf_test::database_url()));
	stage.app.config.local_mode = false;
	stage.config.writes = true;
	stage.open();
	const auto concordia = stage.caller("concordia", { sl::kReadScope, sl::kWriteScope });
	const std::string token = stage.token("concordia", *concordia);
	const auto write = [&](const std::string& user, std::uint16_t operation, const std::string& action, const Json& params) {
		auto answer = concordia->call(operation, token, params, 1, stage.cernere.proof("concordia", concordia->key.fingerprint, user, "login-" + user, { action }));
		if (answer.refused) return Json("refused " + std::to_string(answer.refused->code) + " " + answer.refused->message);
		return answer.body.value_or(Json("lost"));
	};
	const auto refused = [](Code c, const std::string& reason) { return "refused " + std::to_string(code(c)) + " " + reason; };
	const auto fragment = [](const std::string& content) {
		return Json::object({ { "project", "p" }, { "content", content }, { "sourceEventId", "3f1f3d0e-6d8c-4c1a-9f0b-2a6f0a1b2c3d" } });
	};
	Json made;
	CHECK(wait_until([&] {
		made = write("planner", 0x0609, "spec.fragment.create", fragment("扉を開ける"));
		return made.is_object();
	}));
	CHECK_EQ(made.at("fragment").at("createdBy").as_string(), std::string("planner"));
	CHECK_EQ(made.at("fragment").at("source").as_string(), std::string("pf"));
	made = write("planner", 0x0609, "spec.fragment.create", fragment("扉を開ける"));
	CHECK(made.at("replayed").as_bool());
	CHECK_EQ(write("planner", 0x0609, "spec.fragment.create", fragment("別の内容")).as_string(), refused(Code::conflict, "fragment_event_conflict"));
	CHECK_EQ(write("planner", 0x0609, "spec.fragment.create", fragment("")).as_string(), refused(Code::invalid_argument, "invalid_fragment"));
	CHECK_EQ(write("planner", 0x0609, "spec.fragment.create", fragment(std::string(300000, 'a'))).as_string(), refused(Code::invalid_argument, "the request is too large"));
	CHECK_EQ(write("viewer", 0x0609, "spec.fragment.create", fragment("扉")).as_string(), refused(Code::forbidden, "role_required"));
	CHECK_EQ(write("stranger", 0x0609, "spec.fragment.create", fragment("扉")).as_string(), refused(Code::forbidden, "role_required"));

	const auto task = [](int revision, const std::string& status) {
		return Json::object({ { "project", "p" }, { "task", "t" }, { "expectedRevision", revision }, { "status", status }, { "externalRef", Json() } });
	};
	CHECK_EQ(write("planner", 0x060b, "revision.task.update", task(1, "in_progress")).at("task").at("status").as_string(), std::string("in_progress"));
	CHECK_EQ(write("planner", 0x060b, "revision.task.update", task(1, "resolved")).as_string(), refused(Code::conflict, "revision_task_revision_conflict"));

	CHECK_EQ(write("planner", 0x060a, "spec.proposal.decide", Json::object({ { "project", "p" }, { "proposal", "none" }, { "rejectedChanges", Json::array() } })).as_string().substr(0, 12),
		"refused " + std::to_string(code(Code::not_found)));
	const Json evidence = Json::object({ { "project", "p" }, { "scenario", "s" }, { "targetKind", "scenario" }, { "targetId", "s" }, { "kind", "test" }, { "sourceProjectKey", "k" },
		{ "sourceRevision", "r" }, { "sourceRef", "ref" }, { "status", "passed" }, { "expectedScenarioRevision", 1 }, { "payload", Json::object({ { "count", 3 } }) } });
	CHECK_EQ(write("planner", 0x060c, "ux.evidence.create", evidence).as_string(), refused(Code::not_found, "ux_scenario_not_found"));
	db.exec("INSERT INTO ux_scenarios (id, project_id, name, actor, goal, success_outcome, created_by) VALUES ('s', 'p', '道のり', '人', '着く', '着いた', 'u')");
	const Json recorded = write("planner", 0x060c, "ux.evidence.create", evidence);
	CHECK_EQ(recorded.at("evidence").at("recordedBy").as_string(), std::string("planner"));
	//書いた値を応答で運べないなら、書かずに断る
	Json nested = Json::object();
	for (int i = 0; i < 14; ++i) nested = Json::object({ { "a", nested } });
	Json deep = evidence;
	deep.set("sourceRef", "deep");
	deep.set("payload", nested);
	CHECK(write("planner", 0x060c, "ux.evidence.create", deep).is_object());
	deep.set("sourceRef", "deeper");
	deep.set("payload", Json::object({ { "a", nested } }));
	CHECK_EQ(write("planner", 0x060c, "ux.evidence.create", deep).as_string(), refused(Code::invalid_argument, "the request is too large"));
	CHECK_EQ(recorded.at("evidence").at("payload").at("count").as_number(), 3);
	CHECK_EQ(write("planner", 0x060c, "ux.evidence.create", evidence).as_string(), refused(Code::conflict, "ux_evidence_already_recorded"));

	//個人用モードでは、設定した本人の書き込みが、いつもの利用者の物になる
	stage.link.reset();
	stage.app.config.local_mode = true;
	stage.config.owner = "km";
	stage.open();
	stage.cernere.put("concordia", { .key = concordia->key.fingerprint, .inbound = true, .scopes = { sl::kWriteScope } });
	const Json own = Json::object({ { "project", "p" }, { "content", "窓" }, { "sourceEventId", "3f1f3d0e-6d8c-4c1a-9f0b-2a6f0a1b2c3e" } });
	CHECK(wait_until([&] {
		made = write("km", 0x0609, "spec.fragment.create", own);
		return made.is_object();
	}));
	CHECK_EQ(made.at("fragment").at("createdBy").as_string(), std::string("local-reviewer"));
}

PF_TEST_MAIN()
