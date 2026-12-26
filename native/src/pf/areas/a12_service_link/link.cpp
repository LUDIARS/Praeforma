// Domain: service-link
#include "pf/areas/a12_service_link/link.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include <celeritas/node.hpp>

#include "pf/areas/a12_service_link/operations.hpp"
#include "portus/cbor.hpp"
#include "portus/service_session.hpp"
#include "portus/service_trust.hpp"
#include "portus/tls_mutual.hpp"

namespace pf::service_link {

namespace {

constexpr const char* kCernere = "cernere";
constexpr std::uint16_t number(Code code) { return static_cast<std::uint16_t>(code); }

void warn(const std::string& line) { std::fprintf(stderr, "[service-link] %s\n", line.c_str()); }

}

struct ServiceLink::Impl {
	const LinkConfig config;
	const LocalNames names;
	const bool local_mode;
	const Runner runner;
	portus::ServiceTrust trust;	//接続とセッションが使うので、先に作る
	std::string key_sha256;
	std::atomic<bool> closing_cernere{ false };
	std::unique_ptr<celeritas::Node> node;
	std::unique_ptr<portus::ServiceSession> session;

	Impl(const http::AppContext& app, LinkConfig link_config, LocalNames local_names)
		: config(std::move(link_config)), names(std::move(local_names)), local_mode(app.config.local_mode), runner(app),
		  trust(config.service, portus::ServicePeer{ .service = kCernere, .keys = config.cernere_keys }) {
		start_node();
		start_session();
	}
	~Impl() { stop(); }
	Impl(const Impl&) = delete;
	Impl& operator=(const Impl&) = delete;

	void stop() const {
		if (node) node->stop();	//待っている要求を先に終わらせる。セッションはその後ですぐ止まる
		if (session) session->stop();
	}

	net::ServiceAnswer call(const net::ServiceRequest& request) const {
		const auto params = portus::cbor_encode(request.params);
		if (!params.bytes) return { {}, {}, "cannot encode the request" };
		net::ServiceAnswer out;
		for (const bool again : { false, true }) {
			const auto token = session->token_for(request.service);
			if (!token) return { {}, {}, "no credential for " + request.service };
			auto answer = node->peer({ .service = request.service, .local_name = {}, .url = {} }).call({ .operation = request.operation,
				.contract_version = request.contract_version, .service_auth = *token, .subject_auth = {}, .params = *params.bytes }, request.wait);
			out = { std::move(answer.body), {}, std::move(answer.reason) };
			if (answer.refused) out.refused = { .code = answer.refused->code, .retryable = answer.refused->retryable, .message = std::move(answer.refused->message) };
			if (again || !out.refused || out.refused->code != request.unauthenticated) break;
			session->forget_token(request.service);	//期限の前に使えなくなった資格。取り直して、一度だけやり直す
		}
		return out;
	}

	void start_node() {
		celeritas::NodeOptions options;
		options.service = config.service;
		options.local_name = names.own;
		options.identity.private_key_pem = config.private_key_pem;
		try {
			options.identity.certificate_pem = portus::tls_self_signed(config.private_key_pem);
		} catch (const std::invalid_argument&) {
			throw std::runtime_error("the key is not an Ed25519 private key (PEM)");
		}
		key_sha256 = portus::tls_key_sha256(options.identity.certificate_pem).value();
		options.peer_check = [this](const celeritas::PeerKey& key) -> std::optional<std::string> {
			auto service = trust.service_for_key(key.sha256);
			return closing_cernere && service == kCernere ? std::nullopt : service;
		};
		options.verify = [this](const celeritas::Credentials& c) -> std::optional<celeritas::Caller> {
			//一覧に居る相手の資格が通った後なら、一覧を運んだ session はもうある
			const portus::ServiceCall call{ c.service_auth, c.connected_service, c.connected_key };
			const auto operation = std::ranges::find(service_operations(), c.operation, &ServiceOperation::number);
			if (operation == service_operations().end() || operation->writes() == c.subject_auth.empty() || !trust.accepts(call)) return std::nullopt;
			if (!operation->writes()) return celeritas::Caller{ .service = c.connected_service, .subject = {} };
			auto subject = session->subject_for(call, c.subject_auth, operation->name);
			if (!subject) return std::nullopt;
			return celeritas::Caller{ .service = c.connected_service, .subject = std::move(subject->user) };
		};
		for (const ServiceOperation& operation : service_operations()) {
			if (config.writes || !operation.writes()) options.operations.push_back(entrance(operation));
		}
		if (config.port) options.remote = celeritas::RemoteListener{ .address = names.address, .port = *config.port };
		options.log = warn;
		auto started = celeritas::Node::start(std::move(options));
		if (!started.node) throw std::runtime_error("cannot listen: " + std::string(celeritas::to_string(started.error)));
		node = std::move(started.node);
	}

	//だれの操作として動かすか。利用者の役割は、project のメンバーの表が決める
	auth::Identity identity(const celeritas::Caller& caller) const {
		if (!caller.subject) return { .user_id = "service:" + caller.service, .role = "viewer", .display_name = {}, .project_key = {}, .service = true };
		if (!local_mode) return { .user_id = *caller.subject, .role = "general", .display_name = {}, .project_key = {} };
		//個人用モードの利用者は一人だけ。設定した本人のほかは、だれとも見分けられないので断る
		if (config.owner.empty() || *caller.subject != config.owner) throw Refused(Code::forbidden, "the user is not the owner of this workspace");
		return auth::local_identity();
	}

	celeritas::Operation entrance(const ServiceOperation& operation) {
		celeritas::Operation out;
		out.number = operation.number;
		out.contract_versions = { kContractVersion };
		out.errors = { .version_unsupported = number(Code::version_unsupported), .unauthenticated = number(Code::unauthenticated),
			.busy = number(Code::busy), .unavailable = number(Code::unavailable) };
		out.handle = [this, &operation](celeritas::Request&& request, const celeritas::Reply& reply) {
			try {
				check_params(operation, request.params);
				if (!trust.has_scope(request.caller.service, operation.writes() ? kWriteScope : kReadScope)) throw Refused(Code::forbidden, "the service has no permission");
				reply.finish(runner.run(operation, identity(request.caller), request.params));
			} catch (const Refused& e) {
				reply.refuse({ .code = number(e.code), .retryable = e.retryable, .message = e.what(), .diagnostics = {} });
			}
		};
		return out;
	}

	void start_session() {
		const celeritas::Peer cernere = node->peer({ .service = kCernere, .local_name = names.cernere, .url = config.cernere_url });
		if (config.concordia) static_cast<void>(node->peer({ .service = "concordia", .local_name = names.concordia, .url = config.concordia_url }));
		portus::ServiceSessionOptions options;
		options.client_id = config.client_id;
		options.client_secret = config.client_secret;
		options.key_sha256 = key_sha256;
		options.call = [cernere](portus::ServiceLinkOperation operation, const std::string& service_auth, const portus::Json& params, std::chrono::milliseconds wait)
			-> portus::ServiceLinkAnswer {
			auto encoded = portus::cbor_encode(params);
			if (!encoded.bytes) return { std::nullopt, "cannot encode the request", 0 };
			auto answer = cernere.call({ .operation = static_cast<std::uint16_t>(operation), .contract_version = portus::kServiceLinkVersion,
				.service_auth = service_auth, .subject_auth = {}, .params = *std::move(encoded.bytes) }, wait);
			if (answer.refused) return { std::nullopt, std::move(answer.refused->message), answer.refused->code };
			return { std::move(answer.body), std::move(answer.reason), 0 };
		};
		options.changed = [this] { node->recheck_peers(); };
		if (config.writes) {
			//どの操作も単発で、受けた後に続く仕事は無い。失効した利用者の次の要求は subject_for が断る
			options.subject_revoked = [](const std::string&) {};
			options.subject_busy = [](const std::string&) { return false; };
		}
		//待っている要求を戻し、すぐ開き直せるように、Cernere との接続だけを切る
		options.cut = [this] {
			closing_cernere = true;
			node->recheck_peers();
			closing_cernere = false;
		};
		options.log = warn;
		session = std::make_unique<portus::ServiceSession>(trust, std::move(options));
		session->start();
	}
};

ServiceLink::ServiceLink(const http::AppContext& app, LinkConfig config, LocalNames names)
	: impl_(std::make_unique<Impl>(app, std::move(config), std::move(names))) {}
ServiceLink::~ServiceLink() = default;
const std::string& ServiceLink::key_sha256() const { return impl_->key_sha256; }
std::uint16_t ServiceLink::remote_port() const { return impl_->node->remote_port(); }
bool ServiceLink::connected() const { return impl_->session->open(); }
net::ServiceAnswer ServiceLink::call(const net::ServiceRequest& request) const { return impl_->call(request); }
void ServiceLink::stop() { impl_->stop(); }

}
