// Domain: studio
#include "pf/areas/a05_studio/graph.hpp"

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>

#include <unicode/uchar.h>
#include <unicode/unistr.h>

#include "lapilli/text.hpp"
#include "pf/anatomia/client.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/wait_slots.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/net/outbound.hpp"
#include "pf/numeric.hpp"
#include "pf/text/collate.hpp"
#include "pf/text/js_lower.hpp"

namespace pf::studio {

using http::AppError;
using lapilli::Json;

namespace {

//グラフは project 全体なので、共用の既定 (16 MiB) より広くする。Node 版には上限が無い
constexpr std::size_t max_graph_bytes = 128 * 1024 * 1024;

AppError bad_payload() { return AppError("anatomia_bad_payload", 502); }

const Json* member(const Json& object, const char* key) {
	if (!object.is_object()) return nullptr;
	const auto it = object.find(key);
	return it == object.end() ? nullptr : &*it;
}
const std::string& text_member(const Json& object, const char* key) {
	const Json* value = member(object, key);
	if (!value || !value->is_string()) throw bad_payload();
	return value->get_ref<const std::string&>();
}
const Json& array_member(const std::optional<Json>& object, const char* key) {
	const Json* value = object ? member(*object, key) : nullptr;
	if (!value || !value->is_array()) throw bad_payload();
	return *value;
}

const char* relation(const std::string& kind) {
	if (kind == "calls") return "calls";
	if (kind == "depends" || kind == "includes") return "depends";
	if (kind == "implements" || kind == "overrides") return "implements";
	return "related";
}

//オブジェクトのキーのうち、配列の添字になるもの ("0"〜"4294967294" の正準形) は数の昇順で先に並ぶ
std::optional<std::uint64_t> array_index(const std::string& key) {
	if (key.empty() || key.size() > 10 || (key.size() > 1 && key[0] == '0')) return std::nullopt;
	std::uint64_t n = 0;
	for (const char c : key) {
		if (c < '0' || c > '9') return std::nullopt;
		n = n * 10 + static_cast<std::uint64_t>(c - '0');
	}
	return n < 4294967295ULL ? std::optional(n) : std::nullopt;
}

std::string normalized(const std::string& name) { return text::js_to_lower(lapilli::text::js_trim(name)); }

std::optional<Json> get_json(const std::string& path) {
	const http::AnatomiaSlot slot;
	net::Request request;
	request.headers = { { "accept", "application/json" } };
	if (const auto bearer = anatomia::token(); bearer && !bearer->empty()) request.headers.emplace_back("authorization", "Bearer " + *bearer);
	request.max_response_bytes = max_graph_bytes;
	portus::FetchResponse response;
	try {
		response = net::request(net::trim_trailing_slashes(*anatomia::base_url()) + path, request);
	} catch (const net::OutboundError& e) {
		throw AppError("anatomia_unreachable", 502, Json{ { "reason", e.what() } });
	}
	if (!response.ok()) throw AppError("anatomia_upstream_failed", 502, Json{ { "status", response.status }, { "path", path } });
	auto value = json::js_parse_body(response.body);
	if (!value) throw bad_payload();
	return value;
}

}

std::vector<std::string> query_tokens(std::string_view query) {
	std::vector<std::string> out;
	const std::string lower = text::js_to_lower(query);
	const auto text = icu::UnicodeString::fromUTF8(icu::StringPiece(lower.data(), checked_narrow<std::int32_t>(lower.size())));
	icu::UnicodeString word;
	const auto flush = [&] {
		if (word.length() >= 2) {
			std::string token;
			word.toUTF8String(token);
			if (std::find(out.begin(), out.end(), token) == out.end()) out.push_back(std::move(token));
		}
		word.remove();
	};
	for (std::int32_t i = 0; i < text.length(); i = text.moveIndex32(i, 1)) {
		const UChar32 c = text.char32At(i);
		if (c == '_' || (U_GET_GC_MASK(c) & (U_GC_L_MASK | U_GC_N_MASK))) word.append(c);
		else flush();
	}
	flush();
	return out;
}

Graph parse_graph(const std::optional<Json>& value) {
	const Json& nodes = array_member(value, "nodes");
	const Json& edges = array_member(value, "edges");
	Graph out;
	out.nodes.reserve(nodes.size());
	out.edges.reserve(edges.size());
	for (const Json& node : nodes) {
		const Json* range = member(node, "sourceRange");
		const Json* path = range ? member(*range, "filePath") : nullptr;
		out.nodes.push_back({ text_member(node, "id"), text_member(node, "name"), text_member(node, "kind"),
			path && path->is_string() ? path->get<std::string>() : "" });
	}
	for (const Json& edge : edges) out.edges.push_back({ text_member(edge, "from"), text_member(edge, "to"), text_member(edge, "kind") });
	return out;
}

Implementors parse_implementors(const std::optional<Json>& value) {
	Implementors out;
	std::unordered_map<std::string, std::size_t> positions;
	for (const Json& view : array_member(value, "views")) {
		const std::string& domain = text_member(view, "domain");
		std::vector<std::string> ids;
		if (const Json* list = member(view, "implementors"); list && !list->is_null()) {
			if (!list->is_array()) throw bad_payload();
			for (const Json& id : *list) {
				if (!id.is_string()) throw bad_payload();
				ids.push_back(id.get<std::string>());
			}
		}
		//Object.fromEntries: 同じ名前は後の値、位置は最初のまま
		const auto [position, added] = positions.try_emplace(domain, out.size());
		if (added) out.emplace_back(domain, std::move(ids));
		else out[position->second].second = std::move(ids);
	}
	std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
		const auto left = array_index(a.first), right = array_index(b.first);
		return left && (!right || *left < *right);
	});
	return out;
}

Json select_graph(const Graph& graph, const Implementors& implementors, const GraphTarget& target, const std::string& query) {
	const std::optional<std::string> wanted = target.kind == "domain" ? std::optional(normalized(target.name)) : std::nullopt;
	const std::string* domain = nullptr;
	std::unordered_set<std::string> selected;
	std::size_t anchors = 0;
	if (wanted) {
		const auto found = std::find_if(implementors.begin(), implementors.end(), [&](const auto& entry) { return normalized(entry.first) == *wanted; });
		//見つかった名前が "" のときは、Node 版の `domain ?` が偽になり、見つからなかった扱いになる
		if (found != implementors.end() && !found->first.empty()) {
			domain = &found->first;
			selected.insert(found->second.begin(), found->second.end());
			anchors = selected.size();
		}
	}
	const auto tokens = query_tokens(query);
	for (const auto& node : graph.nodes) {
		const std::string haystack = text::js_to_lower(node.name + "\n" + node.path);
		if (std::any_of(tokens.begin(), tokens.end(), [&](const std::string& token) { return haystack.find(token) != std::string::npos; }))
			selected.insert(node.id);
	}
	std::vector<const GraphNode*> kept;
	for (const auto& node : graph.nodes)
		if (selected.contains(node.id)) kept.push_back(&node);
	std::stable_sort(kept.begin(), kept.end(), [](const GraphNode* a, const GraphNode* b) {
		const int by_name = text::js_locale_compare(a->name, b->name, text::Locale::en_US);
		return (by_name ? by_name : text::js_locale_compare(a->id, b->id, text::Locale::en_US)) < 0;
	});
	const std::size_t candidates = kept.size();
	if (candidates > max_graph_nodes) kept.resize(max_graph_nodes);

	Json nodes = Json::array(), edges = Json::array();
	std::unordered_set<std::string> kept_ids, seen;
	for (const GraphNode* node : kept) {
		kept_ids.insert(node->id);
		nodes.push_back(Json{ { "key", node->id }, { "label", node->name }, { "type", node->kind == "file" ? "file" : "symbol" },
			{ "anatomia_ref", Json{ { "path", node->path }, { "symbol", node->name }, { "kind", node->kind } } } });
	}
	for (const auto& edge : graph.edges) {
		if (!kept_ids.contains(edge.from) || !kept_ids.contains(edge.to)) continue;
		const char* mapped = relation(edge.kind);
		if (!seen.insert(edge.from + "|" + edge.to + "|" + mapped).second) continue;
		edges.push_back(Json{ { "from", edge.from }, { "to", edge.to }, { "relation", mapped } });
	}
	std::string summary;
	if (wanted && !wanted->empty() && !domain) summary = "ドメイン「" + target.name + "」は Anatomia の検出ドメインに無し";
	else if (domain) summary = "ドメイン「" + *domain + "」の実装 " + std::to_string(anchors) + " 件をアンカー";
	else summary = "layout/transition 対象は検索語のみで照合";
	summary += " / 検索語 " + std::to_string(tokens.size()) + " 件 / ";
	summary += kept.empty() ? "関連処理は見つからなかった" : "計 " + std::to_string(kept.size()) + " ノードを返却";
	if (candidates > max_graph_nodes)
		summary += " / 上限 " + std::to_string(max_graph_nodes) + " で切り詰め（候補 " + std::to_string(candidates) + "）";
	return Json{ { "nodes", std::move(nodes) }, { "edges", std::move(edges) }, { "summary", std::move(summary) } };
}

Json fetch_graph(const std::string& project, const GraphTarget& target, const std::string& query) {
	const auto base = anatomia::base_url();
	if (!base || base->empty()) {
		throw AppError("anatomia_unconfigured", 503,
			Json{ { "hint", "PRAEFORMA_ANATOMIA_URL を設定すると Studio の関連処理グラフを取得できます。" } });
	}
	const std::string encoded = net::encode_uri_component(project);
	const Graph graph = parse_graph(get_json("/api/graph?project=" + encoded));
	Implementors implementors;
	if (target.kind == "domain") implementors = parse_implementors(get_json("/api/projects/" + encoded + "/domain-view"));
	return select_graph(graph, implementors, target, query);
}

}
