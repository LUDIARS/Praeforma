// Domain: studio
#pragma once
//Anatomia の関連処理グラフの読み取りと選び方 (server/src/lib/anatomia-graph/)。Studio の anatomia-link と UX の根拠が使う
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lapilli/json.hpp"

namespace pf::studio {

constexpr std::size_t max_graph_nodes = 300;

struct GraphTarget {
	std::string kind;	//domain / layout / transition
	std::string name;
};

struct GraphNode {
	std::string id, name, kind, path;
};
struct GraphEdge {
	std::string from, to, kind;
};
struct Graph {
	std::vector<GraphNode> nodes;
	std::vector<GraphEdge> edges;
};
//ドメイン名 → 実装の id。並びは Object.keys() と同じ (parse_implementors がそろえる)
using Implementors = std::vector<std::pair<std::string, std::vector<std::string>>>;

//query.toLowerCase().split(/[^\p{L}\p{N}_]+/u) の、2 文字 (UTF-16) 以上のものを重複なしで
std::vector<std::string> query_tokens(std::string_view query);

//parseGraph / parseImplementors。形が違えば 502 anatomia_bad_payload
Graph parse_graph(const std::optional<lapilli::Json>& value);
Implementors parse_implementors(const std::optional<lapilli::Json>& value);

//selectAnatomiaGraph: { nodes: [{ key, label, type, anatomia_ref }], edges: [{ from, to, relation }], summary }
//  キーの順は Node 版の JSON.stringify と同じ (根拠の版は、この文字列の sha256)
lapilli::Json select_graph(const Graph& graph, const Implementors& implementors, const GraphTarget& target, const std::string& query);

//fetchStudioGraph。接続先は環境変数 (anatomia::base_url / token)
lapilli::Json fetch_graph(const std::string& project, const GraphTarget& target, const std::string& query);

}
