// Domain: screen-flow
#include "pf/anatomia/client.hpp"

#include <algorithm>
#include <stdexcept>

#include "lapilli/text.hpp"
#include "pf/config.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/wait_slots.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/net/outbound.hpp"
#include "pf/text/collate.hpp"
#include "pf/text/js_lower.hpp"
#include "pf/text/js_space.hpp"

namespace pf::anatomia {

using http::AppError;
using lapilli::Json;

namespace {

AppError bad_payload() { return AppError("anatomia_bad_payload", 502); }

std::string project_url(const std::string& repo, std::string_view tail) {
	const auto base = base_url();
	if (!base || base->empty()) throw AppError("anatomia_unconfigured", 503);
	if (!is_valid_repo(repo)) throw AppError::bad_request("bad_anatomia_repo");
	return net::trim_trailing_slashes(*base) + "/api/projects/" + net::encode_uri_component(repo) + std::string(tail);
}

portus::FetchResponse get(const std::string& url, portus::HeaderList headers) {
	const http::AnatomiaSlot slot;
	net::Request req;
	req.headers = std::move(headers);
	try {
		return net::request(url, req);
	} catch (const net::OutboundError& e) {
		throw AppError("anatomia_unreachable", 502, Json{ { "reason", e.what() } });
	}
}

const Json* member(const Json& object, const char* key) {
	if (!object.is_object()) return nullptr;
	const auto it = object.find(key);
	return it == object.end() ? nullptr : &*it;
}
std::optional<std::string> text_member(const Json& object, const char* key) {
	const Json* value = member(object, key);
	return value && value->is_string() ? std::optional(value->get<std::string>()) : std::nullopt;
}

}

std::optional<std::string> base_url() {
	if (auto url = process_env("PRAEFORMA_ANATOMIA_URL")) return url;
	return process_env("ANATOMIA_URL");
}
std::optional<std::string> token() { return process_env("PRAEFORMA_ANATOMIA_TOKEN"); }

bool is_valid_repo(std::string_view repo) {
	bool first = true, slash = false;
	for (const char c : repo) {
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) first = false;
		else if (!first && c == '/' && !slash) first = slash = true;
		else if (first || std::string_view("._-").find(c) == std::string_view::npos) return false;
	}
	return !first;
}

Json domain_organization(const std::string& repo) {
	const std::string url = project_url(repo, "/domain-organization");
	portus::HeaderList headers{ { "accept", "application/json" } };
	if (const auto bearer = token(); bearer && !bearer->empty()) headers.emplace_back("authorization", "Bearer " + *bearer);
	const auto res = get(url, std::move(headers));
	if (!res.ok()) throw AppError("anatomia_upstream_failed", 502, Json{ { "status", res.status } });
	const auto data = json::js_parse_body(res.body);
	const Json* list = data ? member(*data, "domains") : nullptr;
	if (!list || !list->is_array()) throw bad_payload();
	Json domains = Json::array();
	for (const Json& entry : *list) {
		const auto id = text_member(entry, "id"), name = text_member(entry, "name"), status = text_member(entry, "implementationStatus");
		if (!id || !name || !status || (*status != "implemented" && *status != "missing")) throw bad_payload();
		domains.push_back(Json{ { "id", *id }, { "name", *name }, { "purpose", text_member(entry, "purpose").value_or("") },
			{ "implementationStatus", *status } });
	}
	const auto head = text_member(*data, "knowledgeHead");
	return Json{ { "knowledgeHead", head ? Json(*head) : Json() }, { "domains", std::move(domains) } };
}

std::vector<Domain> fetch_domains(const std::string& repo) {
	const auto res = get(project_url(repo, "/domain-view"), {});
	if (res.status == 404) throw AppError::not_found("anatomia_project_not_found");
	if (!res.ok()) throw AppError("anatomia_failed", 502, Json{ { "status", res.status } });
	const auto data = json::js_parse_body(res.body);
	const Json* views = data ? member(*data, "views") : nullptr;
	if (!views || !views->is_array()) throw bad_payload();
	std::vector<Domain> out;
	for (const Json& view : *views) {
		//null の要素は Node 版では v.domain の参照で TypeError になり 500 internal_error
		if (view.is_null()) throw std::runtime_error("Cannot read properties of null (reading 'domain')");
		const auto name = text_member(view, "domain");
		if (!name || name->empty()) continue;
		const Json* count = member(view, "implementorCount");
		out.push_back({ *name, text_member(view, "description"), count && count->is_number() ? count->get<double>() : 0 });
	}
	std::stable_sort(out.begin(), out.end(),
		[](const Domain& a, const Domain& b) { return text::js_locale_compare(a.name, b.name, text::Locale::en_US) < 0; });
	return out;
}

Match match_domain(std::string_view name, const std::vector<Domain>& catalog) {
	const std::string needle = text::js_to_lower(lapilli::text::js_trim(std::string(name)));
	if (needle.empty()) return {};
	for (const auto& domain : catalog)
		if (text::js_to_lower(domain.name) == needle) return { domain.name, {} };
	//needle.replace(/[\s_]+/g, '-')。空白はどれも BMP の 1 単位なので、UTF-16 で見ればサロゲートの対は割れない
	std::u16string joined;
	bool in_run = false;
	for (const char16_t c : lapilli::text::to_utf16(needle)) {
		const bool separator = c == u'_' || text::is_js_space(c);
		if (!separator) joined.push_back(c);
		else if (!in_run) joined.push_back(u'-');
		in_run = separator;
	}
	const std::string normalized = lapilli::text::to_utf8(joined);
	struct Scored {
		const Domain* domain;
		int score;
	};
	std::vector<Scored> scored;
	for (const auto& domain : catalog) {
		const std::string lower = text::js_to_lower(domain.name);
		int score = 0;
		if (lower == normalized) score = 100;
		else if (lower.find(normalized) != std::string::npos || normalized.find(lower) != std::string::npos) score = 50;
		else if (domain.description && !domain.description->empty() && text::js_to_lower(*domain.description).find(needle) != std::string::npos) score = 20;
		if (score > 0) scored.push_back({ &domain, score });
	}
	std::stable_sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) {
		if (a.score != b.score) return a.score > b.score;
		return text::js_locale_compare(a.domain->name, b.domain->name, text::Locale::en_US) < 0;
	});
	if (!scored.empty() && scored.front().score == 100) return { scored.front().domain->name, {} };
	Match out;
	for (std::size_t i = 0; i < scored.size() && i < 5; ++i) out.candidates.push_back(scored[i].domain->name);
	return out;
}

}
