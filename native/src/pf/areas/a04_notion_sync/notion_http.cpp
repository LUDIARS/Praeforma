#include "pf/areas/a04_notion_sync/notion_http.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "lapilli/js_math.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/net/outbound.hpp"

namespace pf::notion {

Failure classify_failure(std::optional<int> status, const std::optional<std::string>& retry_after, double now) {
	if (status == 429) {
		double seconds = retry_after ? lapilli::js_math::js_to_number(*retry_after) : 0;
		if (std::isnan(seconds) || seconds == 0) seconds = 1;
		seconds = std::max(1.0, seconds);
		return { Failure::Kind::rate_limited, now + std::min(seconds * 1000, 8.64e15 - now), 429 };
	}
	if (!status || *status >= 500 || *status == 409 || *status == 408) return {};
	return { Failure::Kind::rejected, 0, *status };
}

double system_now() {
	return static_cast<double>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

Json Http::request(const std::string& method, const std::string& path, const std::optional<Json>& body, const portus::FetchCancelFlag& cancel) {
	{
		std::lock_guard lock(mutex_);
		if (retry_at_ > now_()) throw RequestError({ Failure::Kind::rate_limited, retry_at_, 429 });
	}
	net::Request request;
	request.method = method;
	request.headers = { { "authorization", "Bearer " + token_ }, { "notion-version", "2025-09-03" },
		{ "content-type", "application/json" }, { "user-agent", "praeforma" } };
	if (body) request.body = lapilli::json::stringify(*body);
	request.timeout_ms = 15000;
	request.redirect = net::Redirect::error;
	request.deadline = net::Deadline::abort_signal;
	request.cancel = cancel;
	portus::FetchResponse response;
	try {
		response = net::request("https://api.notion.com/v1" + path, request);
	} catch (const net::OutboundError&) {
		throw RequestError(classify_failure(std::nullopt, std::nullopt, now_()));
	}
	if (!response.ok()) {
		const std::string* header = response.headers.find("retry-after");
		const Failure failure = classify_failure(response.status, header ? std::optional(*header) : std::nullopt, now_());
		if (failure.kind == Failure::Kind::rate_limited) {
			std::lock_guard lock(mutex_);
			retry_at_ = failure.retry_at;
		}
		throw RequestError(failure);
	}
	auto parsed = json::js_parse_body(response.body);
	if (!parsed) throw RequestError::uncertain();
	return std::move(*parsed);
}

}
