// Domain: screen-flow
#include "pf/areas/a07_anatomia/scenes.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "pf/anatomia/client.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/wait_slots.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/net/outbound.hpp"
#include "pf/text/collate.hpp"
#include "pf/text/js_lower.hpp"

namespace pf::areas::a07 {

using http::AppError;
using lapilli::Json;

namespace {

AppError bad_payload() { return AppError("anatomia_bad_payload", 502); }

//value?.[key]。object でないもの (配列・文字列・数) の知らない項目は undefined
const Json* member(const Json* value, const char* key) {
	if (!value || !value->is_object()) return nullptr;
	const auto it = value->find(key);
	return it == value->end() ? nullptr : &*it;
}

//str: 空でない文字列だけ
std::optional<std::string> str(const Json* value) {
	if (!value || !value->is_string() || value->get_ref<const std::string&>().empty()) return std::nullopt;
	return value->get<std::string>();
}

//int: 有限の数の整数部。ほかは 0
double integer(const Json* value) {
	if (!value || !value->is_number()) return 0;
	const double n = value->get<double>();
	return std::isfinite(n) ? std::trunc(n) : 0;
}

bool is_true(const Json* value) { return value && value->is_boolean() && value->get<bool>(); }

Json or_null(std::optional<std::string> value) { return value ? Json(std::move(*value)) : Json(nullptr); }

bool contains_any(std::string_view text, std::initializer_list<std::string_view> words) {
	return std::any_of(words.begin(), words.end(), [&](std::string_view word) { return text.find(word) != std::string_view::npos; });
}

}

std::string suggest_layout_kind(const std::string& kind, const std::string&) {
	//画面らしい種別と由来の route も、どちらにも当たらないものも、Node 版ではすべて ui-2d になる
	const std::string k = text::js_to_lower(kind);
	if (contains_any(k, { "3d", "world", "level", "stage", "map", "field" })) return contains_any(k, { "2d" }) ? "world-2d" : "world-3d";
	return "ui-2d";
}

Json to_scene_proposals(const Json& payload, const std::map<std::string, std::string>& registered) {
	const Json* scenes = member(&payload, "scenes");
	if (!scenes || !scenes->is_array()) scenes = member(&payload, "merged");
	if (!scenes || !scenes->is_array()) throw bad_payload();
	struct Proposal {
		std::string label;
		bool registered;
		Json body;
	};
	std::vector<Proposal> proposals;
	std::set<std::string> seen;
	for (const Json& scene : *scenes) {
		//null の要素は Node 版では scene.id の参照で TypeError になり 500 internal_error
		if (scene.is_null()) throw std::runtime_error("Cannot read properties of null (reading 'id')");
		const auto id = str(member(&scene, "id"));
		if (!id || is_true(member(&scene, "tombstone")) || !seen.insert(*id).second) continue;
		const std::string kind = str(member(&scene, "kind")).value_or("scene");
		const std::string origin = str(member(&scene, "origin")).value_or("static-code");
		const Json* annotation = member(&scene, "annotation");
		const Json* anchor = member(&scene, "sourceAnchor");
		const auto path = str(member(anchor, "path"));
		auto label = str(member(annotation, "label"));
		if (!label) label = str(member(&scene, "label"));
		if (!label) label = id;
		const auto layout = registered.find(*id);
		Json body = Json::object();
		body["scene_id"] = *id;
		body["label"] = *label;
		body["kind"] = kind;
		body["origin"] = origin;
		body["suggested_kind"] = suggest_layout_kind(kind, origin);
		body["evidence"] = path ? Json{ { "path", *path }, { "start_line", integer(member(anchor, "startLine")) },
			{ "end_line", integer(member(anchor, "endLine")) }, { "detector", str(member(anchor, "detector")).value_or("") },
			{ "reason", str(member(anchor, "reason")).value_or("") } } : Json(nullptr);
		body["description"] = or_null(str(member(annotation, "description")));
		body["registered_layout_id"] = layout == registered.end() ? Json(nullptr) : Json(layout->second);
		proposals.push_back({ *label, layout != registered.end(), std::move(body) });
	}
	std::stable_sort(proposals.begin(), proposals.end(), [](const Proposal& a, const Proposal& b) {
		if (a.registered != b.registered) return b.registered;
		return text::js_locale_compare(a.label, b.label, text::Locale::ja) < 0;
	});
	Json reasons = Json::array();
	if (const Json* list = member(&payload, "staleReasons"); list && list->is_array())
		for (const Json& reason : *list)
			if (reason.is_string()) reasons.push_back(reason);
	Json out = Json::object();
	out["stale"] = is_true(member(&payload, "stale"));
	out["stale_reasons"] = std::move(reasons);
	out["proposals"] = Json::array();
	for (auto& proposal : proposals) out["proposals"].push_back(std::move(proposal.body));
	return out;
}

Json fetch_scenes(const std::string& repo, int timeout_ms) {
	const auto base = anatomia::base_url();
	if (!base || base->empty()) throw AppError("anatomia_unconfigured", 503);
	if (!anatomia::is_valid_repo(repo)) throw AppError::bad_request("bad_anatomia_repo");
	const http::AnatomiaSlot slot;
	net::Request request;
	request.timeout_ms = timeout_ms;
	portus::FetchResponse res;
	try {
		res = net::request(net::trim_trailing_slashes(*base) + "/api/projects/" + net::encode_uri_component(repo) + "/scenes", request);
	} catch (const net::OutboundError& e) {
		throw AppError("anatomia_unreachable", 502, Json{ { "reason", e.what() } });
	}
	if (res.status == 404) throw AppError::not_found("anatomia_project_not_found");
	if (!res.ok()) throw AppError("anatomia_failed", 502, Json{ { "status", res.status } });
	auto payload = json::js_parse_body(res.body);
	if (!payload) throw bad_payload();
	return std::move(*payload);
}

}
