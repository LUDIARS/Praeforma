// Domain: management-events
#include "pf/areas/a08_management/cc_delegation.hpp"

#include <algorithm>
#include <chrono>
#include <optional>
#include <utility>

#include "lapilli/json.hpp"
#include "lapilli/text.hpp"
#include "pf/http/app_error.hpp"
#include "pf/runtime/runtime.hpp"

namespace pf::management {

using namespace std::chrono_literals;
using http::AppError;
using lapilli::text::js_length;
using lapilli::text::js_slice;

namespace {

//Concordia の契約 0x0c、版 1
constexpr std::uint16_t kSubmit = 0x0c01, kRead = 0x0c03;
constexpr std::uint16_t kUnauthenticated = 0x0c02, kProjectUnregistered = 0x0c07, kConflict = 0x0c08;
constexpr std::size_t kReadAtOnce = 50, kMaxTitle = 400, kMaxProject = 100;
constexpr int kAttempts = 3;

//答えが届かないときだけ送り直す。どちらの操作も、同じ要求を何度送っても同じ結果になる
//  lost は、答えの届かなかった要求があれば真になる
net::ServiceAnswer ask(const net::ServiceCalls& calls, std::uint16_t operation, const portus::Json& params, bool& lost) {
	const net::ServiceRequest request{ .service = "concordia", .operation = operation, .contract_version = 1, .unauthenticated = kUnauthenticated,
		.params = params, .wait = 5s };
	net::ServiceAnswer answer;
	for (int attempt = 0; attempt < kAttempts && !*stop_flag(); ++attempt) {
		answer = calls.call(request);
		if (answer.body || answer.refused) return answer;
		lost = true;
	}
	throw AppError("cc_unreachable", 502, lapilli::Json{ { "reason", answer.reason } });
}

[[noreturn]] void refuse(const net::ServiceAnswer::Refusal& refused) {
	if (refused.retryable) throw AppError("cc_busy", 503, lapilli::Json{ { "reason", refused.message } });
	throw AppError("cc_failed", 502, lapilli::Json{ { "code", refused.code }, { "reason", refused.message } });
}

Delegation read_row(const portus::Json& row) {
	const portus::Json* id = row.find("id");
	const portus::Json* state = row.find("state");
	const portus::Json* final = row.find("final");
	if (!id || !id->is_string() || id->as_string().empty() || !state || !state->is_string() || !final || !final->is_bool()) throw AppError("cc_bad_payload", 502);
	return { id->as_string(), fold_delegation_state(state->as_string(), final->as_bool()) };
}

}

std::string fold_delegation_state(const std::string& state, bool final) {
	if (state == "done") return "done";
	if (final) return "failed";
	return state == "running" || state == "unknown" ? "running" : "queued";
}

std::string fit_delegation_body(const std::string& head, const std::string& section, const std::string& link, std::size_t limit) {
	const auto text = [&](const std::string& part) { return head + "\n\n" + part + "\n\n---\n全体仕様書 (参考): " + link; };
	std::string whole = text(section);
	if (js_length(whole) <= limit) return whole;
	const std::string note = "\n\n(**対象の節が長いので、途中までを載せた。** 続きは、下の全体仕様書の同じ見出しの節にある。実装の前に必ず読むこと。読めなければ、実装せずに人へ返すこと)";
	const std::size_t rest = js_length(text(note));
	if (rest >= limit) return whole;
	std::string part = js_slice(section, 0, static_cast<long long>(limit - rest));
	//行の途中で切らない。1 行だけの長い節は、そのまま切る
	if (const std::size_t line = part.rfind('\n'); line != std::string::npos && line > part.size() / 2) part.resize(line);
	return text(part + note);
}

void require_delegation_size(const DelegationRequest& request) {
	if (const std::size_t length = js_length(request.body); length > kMaxDelegationBody)
		throw AppError::bad_request("cc_prompt_too_long", lapilli::Json{ { "length", length }, { "max", kMaxDelegationBody } });
}

Delegation submit_delegation(const net::ServiceCalls& calls, const DelegationRequest& request, bool& may_exist) {
	require_delegation_size(request);
	std::optional<net::ServiceAnswer::Refusal> conflict;
	for (const std::string& project : request.projects) {
		if (project.empty() || js_length(project) > kMaxProject) continue;
		const auto answer = ask(calls, kSubmit, portus::Json::object({ { "requestKey", request.request_key }, { "project", project },
			{ "title", js_slice(request.title, 0, static_cast<long long>(kMaxTitle)) }, { "body", request.body }, { "reference", request.reference } }), may_exist);
		if (answer.refused) {
			if (answer.refused->code == kProjectUnregistered) continue;	//この名前では作られていない。次の名前で探す
			if (answer.refused->code == kConflict) {	//前に、ほかの名前で受け付けられている
				conflict = answer.refused;
				may_exist = true;
				continue;
			}
			refuse(*answer.refused);
		}
		may_exist = true;
		const portus::Json* row = answer.body->find("delegation");
		if (!row) throw AppError("cc_bad_payload", 502);
		return read_row(*row);
	}
	if (conflict) refuse(*conflict);
	throw AppError::bad_request("cc_project_unregistered", lapilli::Json{ { "projects", request.projects } });
}

std::map<std::string, std::string> read_delegations(const net::ServiceCalls& calls, const std::vector<std::string>& ids) {
	std::map<std::string, std::string> out;
	bool lost = false;	//読むだけなので、失っても困らない
	for (std::size_t from = 0; from < ids.size(); from += kReadAtOnce) {
		portus::Json batch = portus::Json::array();
		for (std::size_t i = from; i < std::min(ids.size(), from + kReadAtOnce); ++i) batch.push_back(ids[i]);
		const auto answer = ask(calls, kRead, portus::Json::object({ { "ids", batch } }), lost);
		if (answer.refused) refuse(*answer.refused);
		const portus::Json* rows = answer.body->find("delegations");
		if (!rows || !rows->is_array()) throw AppError("cc_bad_payload", 502);
		for (const portus::Json& row : rows->items()) {
			auto delegation = read_row(row);
			out.insert_or_assign(std::move(delegation.id), std::move(delegation.status));
		}
	}
	return out;
}

}
