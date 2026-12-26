// Domain: service-link
#include "pf/areas/a12_service_link/link.hpp"

#include <cstdio>
#include <stdexcept>
#include <utility>

#include <celeritas/node.hpp>

#include "pf/areas/a12_service_link/reads.hpp"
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
	const Reader reader;
	portus::ServiceTrust trust;	//接続とセッションが使うので、先に作る
	std::string key_sha256;
	std::unique_ptr<celeritas::Node> node;
	std::unique_ptr<portus::ServiceSession> session;

	Impl(const http::AppContext& app, LinkConfig link_config, LocalNames local_names)
		: config(std::move(link_config)), names(std::move(local_names)), reader(app),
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
		options.peer_check = [this](const celeritas::PeerKey& key) { return trust.service_for_key(key.sha256); };
		options.verify = [this](const celeritas::Credentials& c) -> std::optional<celeritas::Caller> {
			if (!c.subject_auth.empty() || !trust.accepts({ c.service_auth, c.connected_service, c.connected_key })) return std::nullopt;
			return celeritas::Caller{ .service = c.connected_service, .subject = {} };
		};
		for (const ReadOperation& operation : read_operations()) options.operations.push_back(entrance(operation));
		if (config.port) options.remote = celeritas::RemoteListener{ .address = names.address, .port = *config.port };
		options.log = warn;
		auto started = celeritas::Node::start(std::move(options));
		if (!started.node) throw std::runtime_error("cannot listen: " + std::string(celeritas::to_string(started.error)));
		node = std::move(started.node);
	}

	celeritas::Operation entrance(const ReadOperation& operation) {
		celeritas::Operation out;
		out.number = operation.number;
		out.contract_versions = { kContractVersion };
		out.errors = { .version_unsupported = number(Code::version_unsupported), .unauthenticated = number(Code::unauthenticated),
			.busy = number(Code::busy), .unavailable = number(Code::unavailable) };
		out.handle = [this, &operation](celeritas::Request&& request, const celeritas::Reply& reply) {
			try {
				check_params(operation, request.params);
				if (!trust.has_scope(request.caller.service, kReadScope)) throw Refused(Code::forbidden, "the service has no permission to read");
				reply.finish(reader.read(operation, request.caller.service, request.params));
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
			if (!encoded.bytes) return { std::nullopt, "cannot encode the request" };
			auto answer = cernere.call({ .operation = static_cast<std::uint16_t>(operation), .contract_version = portus::kServiceLinkVersion,
				.service_auth = service_auth, .subject_auth = {}, .params = *std::move(encoded.bytes) }, wait);
			return { std::move(answer.body), answer.refused ? answer.refused->message : answer.reason };
		};
		options.changed = [this] { node->recheck_peers(); };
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
