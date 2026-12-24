// Domain: management-events
#include "pf/areas/a08_management/cc_client.hpp"

#include <utility>

#include "lapilli/text.hpp"
#include "lapilli/url.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/net/outbound.hpp"

namespace pf::management {

using http::AppError;
using lapilli::Json;

namespace {

constexpr int kTimeoutMs = 30'000;
//Concordia の extra_prompt の上限 (JS の length で数える)
constexpr std::size_t kMaxPrompt = 20'000;

Json request(const CcOptions& options, const std::string& path, net::Request input) {
	if (!options.configured()) throw AppError("cc_unconfigured", 503);
	const std::string url = net::trim_trailing_slashes(*options.url) + path;
	input.headers = { { "content-type", "application/json" } };
	if (options.token && !options.token->empty()) input.headers.emplace_back("authorization", "Bearer " + *options.token);
	input.timeout_ms = kTimeoutMs;
	portus::FetchResponse res;
	try {
		//読めない URL の文言は fetch と同じにする
		if (!lapilli::url::parse(url)) throw net::OutboundError(net::OutboundError::Kind::failed, "TypeError: Failed to parse URL from " + url);
		res = net::request(url, input);
	} catch (const net::OutboundError& e) {
		throw AppError("cc_unreachable", 502, Json{ { "reason", e.what() } });
	}
	Json body = json::js_parse_body(res.body).value_or(Json(nullptr));
	if (!res.ok()) throw AppError("cc_failed", 502, Json{ { "status", res.status }, { "body", std::move(body) } });
	return body;
}

std::optional<std::string> text_member(const Json& value, const char* key) {
	if (!value.is_object()) return std::nullopt;
	const auto it = value.find(key);
	return it != value.end() && it->is_string() ? std::optional(it->get<std::string>()) : std::nullopt;
}

}

CcOptions load_cc_options(const EnvLookup& env) {
	CcOptions options;
	options.url = env("PRAEFORMA_CC_URL");
	if (!options.url) options.url = env("CONCORDIA_URL");
	options.token = env("PRAEFORMA_CC_TOKEN");
	options.call_template = env("PRAEFORMA_CC_TEMPLATE");
	return options;
}

std::string fold_cc_status(const std::optional<std::string>& raw) {
	if (raw == "completed") return "done";
	if (raw == "failed" || raw == "spawn_failed") return "failed";
	if (raw == "launching" || raw == "spawned" || raw == "running" || raw == "blocked") return "running";
	return "queued";
}

CcInvocation invoke_delegation(const CcOptions& options, const Json& args, const std::string& extra_prompt) {
	if (!options.call_template || options.call_template->empty()) throw AppError::bad_request("cc_template_required");
	if (const std::size_t length = lapilli::text::js_length(extra_prompt); length > kMaxPrompt)
		throw AppError::bad_request("cc_prompt_too_long", Json{ { "length", length }, { "max", kMaxPrompt } });
	net::Request input;
	input.method = "POST";
	input.body = lapilli::json::stringify(Json{ { "call_name", *options.call_template }, { "args", args }, { "extra_prompt", extra_prompt },
		{ "triggered_by", "praeforma" } });
	const Json body = request(options, "/v1/delegation/invoke", std::move(input));
	//今の Concordia は { run: { id } }、前の版は { run_id }
	const auto run = body.is_object() ? body.find("run") : body.end();
	auto run_id = run == body.end() ? std::nullopt : text_member(*run, "id");
	if (!run_id) run_id = text_member(body, "run_id");
	if (!run_id) throw AppError("cc_bad_payload", 502);
	return { std::move(*run_id), text_member(body, "prompt_file_path") };
}

std::string fetch_run_status(const CcOptions& options, const std::string& run_id, const portus::FetchCancelFlag& cancel) {
	net::Request input;
	input.cancel = cancel;
	const Json body = request(options, "/v1/delegation/runs/" + net::encode_uri_component(run_id), std::move(input));
	const auto run = body.is_object() ? body.find("run") : body.end();
	return fold_cc_status(run == body.end() ? std::nullopt : text_member(*run, "status"));
}

}
