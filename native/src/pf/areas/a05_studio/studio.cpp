// Domain: studio
#include <algorithm>
#include <initializer_list>
#include <unordered_map>

#include "lapilli/json.hpp"
#include "pf/areas/a05_studio/graph.hpp"
#include "pf/areas/a05_studio/routes.hpp"
#include "pf/areas/a05_studio/sql.hpp"
#include "pf/areas/a05_studio/suggest.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/generation.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::studio {

using lapilli::Json;
using lapilli::json::stringify;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;
using routes::field;
using routes::parse_body;

namespace {

const std::vector<std::string>& edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner" };
	return roles;
}

//--- 入力の形 ---

zod::SchemaPtr target_with(const zod::ObjectSchema::Shape& more) {
	using namespace zod;
	return object({
		{ "target_kind", enum_({ "domain", "scene", "transition" }) },
		{ "target_id", string()->min(1) },
	})->extend(more);
}
const zod::Schema& ingest_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "material", string()->min(1)->max(50000) },
		{ "kind", optional(enum_({ "spec-doc", "screen-list", "anatomia-result", "other" })) },
	});
	return *schema;
}
const zod::Schema& suggest_schema() {
	static const auto schema = target_with({ { "note", zod::optional(zod::string()->max(4000)) } });
	return *schema;
}
const zod::Schema& link_schema() {
	static const auto schema = target_with({ { "query", zod::optional(zod::string()->max(2000)) } });
	return *schema;
}
const zod::Schema& node_patch_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "status", optional(enum_({ "linked", "candidate", "dismissed" })) },
		{ "label", optional(string()->min(1)->max(300)) },
		{ "meta", optional(record(unknown())) },
	});
	return *schema;
}
const zod::Schema& node_create_schema() {
	using namespace zod;
	static const auto schema = target_with({
		{ "label", string()->min(1)->max(300) },
		{ "node_key", optional(string()->min(1)->max(300)) },
		{ "node_type", optional(enum_({ "symbol", "file", "domain", "spec", "external" })) },
	});
	return *schema;
}
const zod::Schema& edge_create_schema() {
	using namespace zod;
	static const auto schema = target_with({
		{ "from_node", string()->min(1) },
		{ "to_node", string()->min(1) },
		{ "relation", optional(enum_({ "calls", "depends", "implements", "related" })) },
	});
	return *schema;
}
std::string text_or(const Json& data, const char* key, const std::string& fallback) {
	const Json* value = field(data, key);
	return value ? value->get<std::string>() : fallback;
}

//--- 対象 ---

//画面での種別 (scene) を、DB とグラフの種別 (layout) にする
std::string graph_kind(const std::string& kind) { return kind == "scene" ? "layout" : kind; }

struct Target {
	std::string name;
	std::string description;	//無ければ空 (使う側は空と区別しない)
	std::optional<std::string> anatomia_domain;
};

std::string transition_name(Connection& db, const Json& transition) {
	if (const auto label = text_of(transition, "label")) return *label;
	const std::string to_id = transition.at("toLayoutId").get<std::string>();
	const auto to = select_one(db, db::layouts(), "\"layouts\".\"id\" = ?", { to_id });
	std::string origin = "(画面)";
	if (const auto source = text_of(transition, "sourceObjectId"); source && !source->empty()) {
		if (const auto placement = select_one(db, db::layout_objects(), "\"layout_objects\".\"id\" = ?", { *source })) {
			const auto object = select_one(db, db::objects(), "(\"objects\".\"id\" = ? AND \"objects\".\"project_id\" = ?)",
				{ placement->at("objectId").get<std::string>(), transition.at("projectId").get<std::string>() });
			if (object) origin = text_of(*object, "label").value_or(origin);
		}
	}
	return "[" + origin + "] " + transition.at("trigger").get<std::string>() + " → " + (to ? to->at("name").get<std::string>() : to_id);
}

Target resolve_target(Connection& db, const std::string& pid, const std::string& kind, const std::string& id) {
	const auto find = [&](const db::Table& table, const char* missing) {
		auto row = select_one(db, table, "(\"" + table.name + "\".\"project_id\" = ? AND \"" + table.name + "\".\"id\" = ?)", { pid, id });
		if (!row) throw AppError::not_found(missing);
		return std::move(*row);
	};
	if (kind == "transition") {
		const Json row = find(db::transitions(), "transition_not_found");
		return { transition_name(db, row), text_of(row, "condition").value_or(""), std::nullopt };
	}
	const Json row = kind == "domain" ? find(db::domains(), "domain_not_found") : find(db::layouts(), "scene_not_found");
	return { row.at("name").get<std::string>(), text_of(row, "description").value_or(""),
		kind == "domain" ? text_of(row, "anatomiaDomain") : std::nullopt };
}

std::string project_name(Connection& db, const std::string& pid) {
	const auto row = select_one(db, db::projects(), "\"projects\".\"id\" = ?", { pid });
	return row ? row->at("name").get<std::string>() : pid;
}

std::string anatomia_project(Connection& db, const std::string& pid) {
	const auto row = select_one(db, db::projects(), "\"projects\".\"id\" = ?", { pid });
	if (!row) throw AppError::not_found("project_not_found");
	const auto repo = text_of(*row, "anatomiaRepo");
	if (!repo || repo->empty()) throw AppError::conflict("anatomia_repo_unset");
	return *repo;
}

//対象に結び付いた、削除されていない要件の題名 (loadRequirementsForTarget のうち提案に使うもの)
std::vector<std::string> requirement_titles(Connection& db, const std::string& pid, const std::string& kind, const std::string& id) {
	Values values{ pid };
	std::string holes;
	for (const Json& row : select_rows(db, db::spec_targets(), "WHERE (\"spec_targets\".\"kind\" = ? AND \"spec_targets\".\"ref_id\" = ?)", { kind, id })) {
		values.push_back(row.at("specId").get<std::string>());
		holes += holes.empty() ? "?" : ", ?";
	}
	std::vector<std::string> titles;
	if (holes.empty()) return titles;
	for (const Json& row : select_rows(db, db::specs(),
			"WHERE (\"specs\".\"project_id\" = ? AND \"specs\".\"id\" IN (" + holes + ") AND \"specs\".\"deleted_at\" IS NULL)", values))
		titles.push_back(row.at("title").get<std::string>());
	return titles;
}

//--- 応答の形 (snake_case) ---

Json picked(const db::Table& table, const Json& row, std::initializer_list<const char*> omitted) {
	Json out = Json::object();
	for (const auto& column : table.columns)
		if (std::none_of(omitted.begin(), omitted.end(), [&](const char* name) { return column.name == name; })) out[column.name] = row.at(column.key);
	return out;
}
Json node_json(const Json& row) { return picked(db::code_graph_nodes(), row, {}); }

Json load_graph(Connection& db, const std::string& pid, const std::string& kind, const std::string& id) {
	const auto rows = [&](const db::Table& table, const std::string& order) {
		const std::string t = "\"" + table.name + "\".";
		return select_rows(db, table, "WHERE (" + t + "\"project_id\" = ? AND " + t + "\"target_kind\" = ? AND " + t + "\"target_id\" = ?)" + order, { pid, kind, id });
	};
	Json nodes = Json::array(), edges = Json::array();
	for (const Json& row : rows(db::code_graph_nodes(), " ORDER BY \"code_graph_nodes\".\"label\" ASC")) nodes.push_back(node_json(row));
	for (const Json& row : rows(db::code_graph_edges(), "")) edges.push_back(picked(db::code_graph_edges(), row, { "meta" }));
	return Json{ { "nodes", std::move(nodes) }, { "edges", std::move(edges) } };
}

//--- ルート ---

Reply ingest(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid");
	std::string prompt;
	{
		auto lease = open_db(app);
		require_role(*lease, pid, edit_roles());
		const Json data = parse_body(ctx, ingest_schema(), "bad_body");
		prompt = ingest_prompt(project_name(*lease, pid), data.at("material").get<std::string>(), text_or(data, "kind", "other"));
	}
	//CLI を待つ間は DB の接続を返しておく
	const LlmSlot slot;
	namespace generation = routes::generation;
	return json_reply(Json{ { "proposal", ingest_proposal(generation::extract(generation::run(slot, generation::Mode::plain, prompt, app))) } });
}

Reply suggest(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid");
	std::string prompt;
	{
		auto lease = open_db(app);
		Connection& db = *lease;
		require_role(db, pid, edit_roles());
		const Json data = parse_body(ctx, suggest_schema(), "bad_body");
		const std::string kind = data.at("target_kind").get<std::string>(), id = data.at("target_id").get<std::string>();
		const Target target = resolve_target(db, pid, kind, id);
		prompt = suggest_prompt({ project_name(db, pid), kind, target.name, target.description, requirement_titles(db, pid, graph_kind(kind), id),
			text_or(data, "note", "") });
	}
	const LlmSlot slot;
	namespace generation = routes::generation;
	return json_reply(Json{ { "requirements", suggested_requirements(generation::extract(generation::run(slot, generation::Mode::plain, prompt, app))) } });
}

struct Link {
	std::string pid, kind, id, query;
};

void record_run(Connection& db, const std::string& run_id, const Link& link, const std::string& status, std::size_t nodes, std::size_t edges,
	const std::string& summary, const Json& raw) {
	run(db, "INSERT INTO \"code_graph_runs\" (\"id\", \"project_id\", \"target_kind\", \"target_id\", \"query\", \"status\", \"node_count\", "
		"\"edge_count\", \"summary\", \"raw\", \"requested_by\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
		{ run_id, link.pid, link.kind, link.id, link.query, status, std::to_string(nodes), std::to_string(edges), summary, stringify(raw),
			current_identity().user_id });
}

//節は node_key で更新か追加 (人が付けた status は保つ)。node_key → 行の id
std::unordered_map<std::string, std::string> save_nodes(Connection& db, const Link& link, const Json& nodes) {
	std::unordered_map<std::string, std::string> ids;
	for (const Json& node : nodes) {
		const std::string key = node.at("key").get<std::string>(), label = node.at("label").get<std::string>(), ref = stringify(node.at("anatomia_ref"));
		const auto existing = select_one(db, db::code_graph_nodes(), "(\"code_graph_nodes\".\"project_id\" = ? AND \"code_graph_nodes\".\"target_kind\" = ? "
			"AND \"code_graph_nodes\".\"target_id\" = ? AND \"code_graph_nodes\".\"node_key\" = ?)", { link.pid, link.kind, link.id, key });
		std::string id;
		if (existing) {
			id = existing->at("id").get<std::string>();
			run(db, "UPDATE \"code_graph_nodes\" SET \"label\" = ?, \"anatomia_ref\" = ?, \"updated_at\" = ? WHERE \"id\" = ?", { label, ref, now_timestamp(), id });
		} else {
			id = new_ulid();
			run(db, "INSERT INTO \"code_graph_nodes\" (\"id\", \"project_id\", \"target_kind\", \"target_id\", \"node_key\", \"label\", \"node_type\", "
				"\"anatomia_ref\", \"source\", \"status\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, 'anatomia', 'linked')",
				{ id, link.pid, link.kind, link.id, key, label, node.at("type").get<std::string>(), ref });
		}
		ids[key] = id;
	}
	return ids;
}

void save_edge(Connection& db, const Link& link, const std::string& from, const std::string& to, const std::string& relation, const char* source) {
	run(db, "INSERT INTO \"code_graph_edges\" (\"id\", \"project_id\", \"target_kind\", \"target_id\", \"from_node\", \"to_node\", \"relation\", \"source\") "
		"VALUES (?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT DO NOTHING", { new_ulid(), link.pid, link.kind, link.id, from, to, relation, source });
}

Reply anatomia_link(const AppContext& app, RequestContext& ctx) {
	Link link{ path_param(ctx, "pid"), "", "", "" };
	GraphTarget target;
	std::string repo;
	{
		auto lease = open_db(app);
		Connection& db = *lease;
		require_role(db, link.pid, edit_roles());
		const Json data = parse_body(ctx, link_schema(), "bad_body");
		const std::string kind = data.at("target_kind").get<std::string>();
		link.kind = graph_kind(kind);
		link.id = data.at("target_id").get<std::string>();
		const Target found = resolve_target(db, link.pid, kind, link.id);
		repo = anatomia_project(db, link.pid);
		link.query = text_or(data, "query", found.name + " の関連処理");
		target = { link.kind, found.anatomia_domain.value_or(found.name) };
	}
	Json graph;
	try {
		graph = fetch_graph(repo, target, link.query);
	} catch (const AppError& e) {
		//失敗も run に残してから返す
		auto lease = open_db(app);
		const Json body = e.to_json();
		const Json* detail = field(body, "detail");
		record_run(*lease, new_ulid(), link, e.error() == "anatomia_unconfigured" ? "anatomia_unconfigured" : "error", 0, 0, e.error(),
			detail ? *detail : Json::object());
		throw;
	}
	//Node 版と同じく、1 行ずつ書く (途中で失敗すると、そこまでの行は残る)
	auto lease = open_db(app);
	Connection& db = *lease;
	const auto ids = save_nodes(db, link, graph.at("nodes"));
	std::size_t edges = 0;
	for (const Json& edge : graph.at("edges")) {
		save_edge(db, link, ids.at(edge.at("from").get<std::string>()), ids.at(edge.at("to").get<std::string>()), edge.at("relation").get<std::string>(), "anatomia");
		++edges;	//既にある辺も数える
	}
	const std::size_t nodes = graph.at("nodes").size();
	const std::string run_id = new_ulid(), summary = graph.at("summary").get<std::string>();
	record_run(db, run_id, link, "ok", nodes, edges, summary, graph);
	record_audit(db, { link.pid, "studio.anatomia_link", link.kind, link.id, Json{ { "nodes", nodes }, { "edges", edges } } });
	Json out{ { "run_id", run_id }, { "summary", summary } };
	out.update(load_graph(db, link.pid, link.kind, link.id));
	return json_reply(out);
}

Reply get_graph(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, all_roles());
	const std::string kind = query_param(ctx, "target_kind"), id = query_param(ctx, "target_id");
	if ((kind != "domain" && kind != "scene") || id.empty()) throw AppError::bad_request("target_kind (domain|scene) と target_id が必要です");
	Json out = load_graph(db, pid, graph_kind(kind), id);
	const auto latest = select_one(db, db::code_graph_runs(), "(\"code_graph_runs\".\"project_id\" = ? AND \"code_graph_runs\".\"target_kind\" = ? "
		"AND \"code_graph_runs\".\"target_id\" = ?) ORDER BY \"code_graph_runs\".\"created_at\" DESC", { pid, graph_kind(kind), id });
	out["latest_run"] = latest ? picked(db::code_graph_runs(), *latest, { "raw", "requested_by" }) : Json(nullptr);
	return json_reply(out);
}

Reply update_node(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string id = path_param(ctx, "nid");
	const Json data = parse_body(ctx, node_patch_schema(), "bad_body");
	std::string set = "\"updated_at\" = ?";
	Values values{ now_timestamp() };
	for (const char* key : { "status", "label", "meta" }) {
		const Json* value = field(data, key);
		if (!value) continue;
		set += std::string(", \"") + key + "\" = ?";
		values.push_back(value->is_string() ? value->get<std::string>() : stringify(*value));
	}
	values.insert(values.end(), { id, pid });
	run(db, "UPDATE \"code_graph_nodes\" SET " + set + " WHERE (\"id\" = ? AND \"project_id\" = ?)", values);
	const auto row = select_one(db, db::code_graph_nodes(), "(\"code_graph_nodes\".\"id\" = ? AND \"code_graph_nodes\".\"project_id\" = ?)", { id, pid });
	if (!row) throw AppError::not_found();
	return json_reply(Json{ { "node", node_json(*row) } });
}

Reply create_node(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const Json data = parse_body(ctx, node_create_schema(), "bad_body");
	const std::string id = new_ulid();
	run(db, "INSERT INTO \"code_graph_nodes\" (\"id\", \"project_id\", \"target_kind\", \"target_id\", \"node_key\", \"label\", \"node_type\", \"source\", "
		"\"status\") VALUES (?, ?, ?, ?, ?, ?, ?, 'manual', 'linked')",
		{ id, pid, graph_kind(data.at("target_kind").get<std::string>()), data.at("target_id").get<std::string>(), text_or(data, "node_key", "manual:" + id),
			data.at("label").get<std::string>(), text_or(data, "node_type", "external") });
	const auto row = select_one(db, db::code_graph_nodes(), "\"code_graph_nodes\".\"id\" = ?", { id });
	if (!row) throw AppError::internal("node_create_failed");
	return json_reply(Json{ { "node", node_json(*row) } }, 201);
}

Reply delete_node(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string id = path_param(ctx, "nid");
	if (!routes::in_project(db, "code_graph_nodes", pid, id)) return json_reply(Json{ { "ok", true } });
	//端の辺を先に消す (外部キー)
	run(db, "DELETE FROM \"code_graph_edges\" WHERE \"from_node\" = ?", { id });
	run(db, "DELETE FROM \"code_graph_edges\" WHERE \"to_node\" = ?", { id });
	run(db, "DELETE FROM \"code_graph_nodes\" WHERE \"id\" = ?", { id });
	return json_reply(Json{ { "ok", true } });
}

Reply create_edge(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const Json data = parse_body(ctx, edge_create_schema(), "bad_body");
	for (const char* key : { "from_node", "to_node" })
		if (!routes::in_project(db, "code_graph_nodes", pid, data.at(key).get<std::string>())) throw AppError::bad_request("node_not_in_project");
	save_edge(db, { pid, graph_kind(data.at("target_kind").get<std::string>()), data.at("target_id").get<std::string>(), "" },
		data.at("from_node").get<std::string>(), data.at("to_node").get<std::string>(), text_or(data, "relation", "related"), "manual");
	return json_reply(Json{ { "ok", true } }, 201);
}

Reply delete_edge(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, edit_roles());
	run(*lease, "DELETE FROM \"code_graph_edges\" WHERE (\"id\" = ? AND \"project_id\" = ?)", { path_param(ctx, "eid"), pid });
	return json_reply(Json{ { "ok", true } });
}

}

std::vector<portus::RouteDef> studio_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string base = "/api/projects/{pid}/studio";
	const auto add = [&](const char* method, const char* path, Reply (*handler)(const AppContext&, RequestContext&)) {
		r.emplace_back(method, base + path, [&app, handler](RequestContext& ctx) { return handler(app, ctx); });
	};
	add("POST", "/ingest", ingest);
	add("POST", "/suggest", suggest);
	add("POST", "/anatomia-link", anatomia_link);
	add("GET", "/graph", get_graph);
	add("POST", "/graph/nodes", create_node);
	add("PATCH", "/graph/nodes/{nid}", update_node);
	add("DELETE", "/graph/nodes/{nid}", delete_node);
	add("POST", "/graph/edges", create_edge);
	add("DELETE", "/graph/edges/{eid}", delete_edge);
	return r;
}

}
