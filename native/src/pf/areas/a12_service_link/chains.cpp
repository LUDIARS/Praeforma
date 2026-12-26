// Domain: service-link
#include "pf/areas/a12_service_link/chains.hpp"

#include <cstdio>
#include <exception>
#include <utility>

#include "pf/areas/a12_service_link/operations.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "portus/util.hpp"

namespace pf::service_link {

using portus::ChainKey;

namespace {

constexpr std::uint16_t number(Code code) { return static_cast<std::uint16_t>(code); }

//形は ChainService が先に確かめている
ChainKey key_of(const celeritas::Request& request) {
	const auto context = portus::parse_chain_context(request.params.at("ctx")).value.value();
	return { .service = request.caller.service, .chain = context.chain, .call = context.call };
}

}

Chains::Chains(const http::AppContext& app, Authorize authorize, std::function<bool(const std::string&)> subject_valid)
	: app_(app), authorize_(std::move(authorize)), service_(options(std::move(subject_valid))),
	  composer_(std::make_unique<structure::Composer>(app, service_.advancer(), app.log)) {
	if (!app.db.ok || !app.pool) return;
	ledger_.emplace(app.pool, app.log);
	restore();
}

Chains::~Chains() { stop(); }

celeritas::ChainServiceOptions Chains::options(std::function<bool(const std::string&)> subject_valid) {
	celeritas::ChainServiceOptions out;
	out.host.subject_valid = std::move(subject_valid);
	out.stop = [this](const ChainKey& key, std::span<const std::string>) { composer_->stop(key); };
	out.save = [this](const portus::ChainRecord& record) { return ledger_ && ledger_->save(record); };
	out.forget = [this](const ChainKey& key) { if (ledger_) ledger_->forget(key); };
	out.log = [](const std::string& line) { std::fprintf(stderr, "[service-link] %s\n", line.c_str()); };
	return out;
}

void Chains::restore() {
	const auto declaration = structure::compose_operation(kComposeOperation);
	const auto done = ledger_->restore(portus::now_ms(), [&](const portus::ChainRecord& record) {
		if (record.operation != declaration.operation || !service_.restore(record, declaration)) return false;
		subjects_[record.key] = record.subject;
		return true;
	});
	if (done.accepted + done.refused + done.expired > 0)
		std::fprintf(stderr, "[service-link] chains: %zu restored, %zu unusable, %zu expired\n", done.accepted, done.refused, done.expired);
}

std::vector<celeritas::Operation> Chains::operations() {
	celeritas::ChainEntrance compose;
	compose.declaration = structure::compose_operation(kComposeOperation);
	compose.errors = { .version_unsupported = number(Code::version_unsupported), .unauthenticated = number(Code::unauthenticated),
		.busy = number(Code::busy), .unavailable = number(Code::unavailable) };
	compose.check = [this](const celeritas::Request& request) { return check(request); };
	compose.begin = [this](const ChainKey& key, const celeritas::Request& request) { begin(key, request); };
	std::vector<celeritas::ChainEntrance> entrances;
	entrances.push_back(std::move(compose));
	return service_.operations(std::move(entrances));
}

//同じ要求の出し直しも通る。その分は、始めずに今の封筒で答えるので、混み具合を見ない
std::optional<celeritas::Refusal> Chains::check(const celeritas::Request& request) {
	try {
		const auto wanted = structure::parse_compose_request(request.params);
		if (!wanted) throw Refused(Code::invalid_argument, "invalid compose request");
		const auth::IdentityScope scope(authorize_(request.caller));
		{
			auto lease = http::open_db(app_);
			http::require_role(*lease, wanted->project, { "owner", "planner" });
			if (!structure::compose_target_exists(*lease, *wanted)) throw Refused(Code::not_found, "not_found");
		}
		if (!retained(key_of(request)) && structure::compose_busy(wanted->project)) {
			const auto busy = portus::ChainError::busy;
			return celeritas::Refusal{ .code = static_cast<std::uint16_t>(busy), .retryable = true, .message = portus::to_string(busy), .diagnostics = {} };
		}
		return std::nullopt;
	} catch (const std::exception& e) {
		const Refused refused = refused_by(e, kComposeName);
		return celeritas::Refusal{ .code = number(refused.code), .retryable = refused.retryable, .message = refused.what(), .diagnostics = {} };
	}
}

void Chains::begin(const ChainKey& key, const celeritas::Request& request) {
	{
		const std::lock_guard lock(mutex_);
		subjects_[key] = request.caller.subject.value_or("");
	}
	try {
		composer_->begin(key, structure::parse_compose_request(request.params).value());
	} catch (const http::AppError&) {
		//確かめてから受け付けるまでの間に、同じ project の別の組み立てが始まった
		service_.advance(key, [&](portus::ChainTree& tree, std::int64_t now) {
			(void)tree.start(key.call, now);
			(void)tree.fail(key.call, { "busy", true, std::nullopt }, portus::UnitEffect::none, now);
		});
	}
}

bool Chains::retained(const ChainKey& key) {
	return service_.advance(key, [](portus::ChainTree&, std::int64_t) {});
}

bool Chains::has_work_for(const std::string& subject) {
	std::vector<ChainKey> keys;
	{
		const std::lock_guard lock(mutex_);
		for (const auto& [key, owner] : subjects_)
			if (owner == subject) keys.push_back(key);
	}
	bool found = false;
	for (const ChainKey& key : keys) {
		if (retained(key)) {
			found = true;
			continue;
		}
		const std::lock_guard lock(mutex_);
		subjects_.erase(key);
	}
	return found;
}

void Chains::stop() {
	service_.stop();
	composer_.reset();
}

}
