// Domain: spec-authoring
#include "pf/routes/domain_definitions.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

const std::vector<std::string>& definer_roles() {
	static const std::vector<std::string> roles = { "owner", "planner" };
	return roles;
}

//--- shared/domain-relations.ts ---

struct RelationDomain {
	std::string id;
	std::optional<std::string> parent_id;
	std::optional<std::string> kind;	//definition_kind
};
struct Membership {
	std::string core_id, business_id;
};
struct Relation {
	std::string from, to;
	bool membership;
};

//domainRelations: 旧来の親子リンクと所属 (多対多) を並べる。同じ辺は後のものが種類を上書きする (Map の位置はそのまま)
std::vector<Relation> domain_relations(const std::vector<RelationDomain>& domains, const std::vector<Membership>& memberships) {
	std::set<std::string> ids;
	for (const auto& d : domains) ids.insert(d.id);
	std::vector<Relation> relations;
	std::map<std::string, std::size_t> index;
	const auto set = [&](Relation r) {
		const std::string key = r.from + ":" + r.to;
		if (const auto it = index.find(key); it != index.end()) relations[it->second] = std::move(r);
		else {
			index.emplace(key, relations.size());
			relations.push_back(std::move(r));
		}
	};
	const auto is_kind = [&](const std::string& id, const char* kind) {
		return std::any_of(domains.begin(), domains.end(), [&](const RelationDomain& d) { return d.id == id && d.kind == kind; });
	};
	for (const auto& d : domains) {
		if (d.parent_id && !d.parent_id->empty() && ids.count(*d.parent_id)) {
			const auto parent = std::find_if(domains.begin(), domains.end(), [&](const RelationDomain& p) { return p.id == *d.parent_id; });
			set({ *d.parent_id, d.id, parent != domains.end() && parent->kind == "core" && d.kind == "business" });
		}
	}
	for (const auto& m : memberships)
		if (is_kind(m.core_id, "core") && is_kind(m.business_id, "business")) set({ m.core_id, m.business_id, true });
	return relations;
}

//reaches: from から辺をたどって target に着くか
bool reaches(const std::vector<Relation>& relations, const std::string& from, const std::string& target) {
	std::vector<std::string> pending{ from };
	std::set<std::string> seen;
	while (!pending.empty()) {
		const std::string id = pending.back();
		pending.pop_back();
		if (id == target) return true;
		if (seen.count(id)) continue;
		seen.insert(id);
		for (const auto& edge : relations)
			if (edge.from == id) pending.push_back(edge.to);
	}
	return false;
}

//--- db/domain-assignment.ts ---

std::vector<Membership> read_memberships(Connection& db, const std::string& pid) {
	auto stmt = db.prepare("SELECT m.core_id,m.business_id FROM domain_memberships m\n"
		"    JOIN domains c ON c.id=m.core_id AND c.project_id=m.project_id\n"
		"    JOIN domains b ON b.id=m.business_id AND b.project_id=m.project_id\n"
		"    WHERE m.project_id=? AND c.definition_kind='core' AND b.definition_kind='business'");
	stmt.bind_all(pid);
	std::vector<Membership> out;
	stmt.for_each([&](const db::Row& row) { out.push_back({ std::string(row.text(0)), std::string(row.text(1)) }); });
	return out;
}

//assignBusinessDomains: project を錠で押さえ、選んだもの全体を確かめてから足す (他の所属は残す)
void assign_business_domains(Connection& db, const std::string& pid, const std::string& core_id, const std::vector<std::string>& business_ids) {
	std::vector<std::string> ids;
	for (const auto& id : business_ids)
		if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
	if (ids.empty() || ids.size() > 100) throw AppError::bad_request("business_selection_required");
	in_transaction(db, [&] {
		{
			auto stmt = db.prepare("SELECT id FROM projects WHERE id=? AND deleted_at IS NULL FOR UPDATE");
			stmt.bind_all(pid);
			if (!stmt.first([](const db::Row&) { return true; })) throw AppError::not_found("project_not_found");
		}
		std::vector<RelationDomain> domains;
		{
			auto stmt = db.prepare("SELECT id,parent_id,definition_kind FROM domains WHERE project_id=? ORDER BY id FOR UPDATE");
			stmt.bind_all(pid);
			stmt.for_each([&](const db::Row& row) {
				domains.push_back({ std::string(row.text(0)), row.optional_text(1), row.optional_text(2) });
			});
		}
		const auto has = [&](const std::string& id, const char* kind) {
			return std::any_of(domains.begin(), domains.end(), [&](const RelationDomain& d) { return d.id == id && d.kind == kind; });
		};
		if (!has(core_id, "core") || std::any_of(ids.begin(), ids.end(), [&](const std::string& id) { return !has(id, "business"); })) {
			throw AppError::conflict("business_domain_not_available");
		}
		std::vector<Membership> memberships;
		{
			auto stmt = db.prepare("SELECT core_id,business_id FROM domain_memberships WHERE project_id=? FOR UPDATE");
			stmt.bind_all(pid);
			stmt.for_each([&](const db::Row& row) { memberships.push_back({ std::string(row.text(0)), std::string(row.text(1)) }); });
		}
		//足そうとしている辺どうしも循環を作りうるので、既存と今回の分をまとめて見る
		for (const auto& id : ids) memberships.push_back({ core_id, id });
		const auto relations = domain_relations(domains, memberships);
		for (const auto& id : ids)
			if (reaches(relations, id, core_id)) throw AppError::conflict("domain_relation_cycle");
		for (const auto& id : ids) {
			auto insert = db.prepare("INSERT INTO domain_memberships(project_id,core_id,business_id) VALUES(?,?,?) "
				"ON CONFLICT(project_id,core_id,business_id) DO NOTHING");
			insert.bind_all(pid, core_id, id);
			insert.run();
		}
	});
}

const zod::Schema& business_selection_schema() {
	using namespace zod;
	static const auto schema = object({ { "businessIds", array(string()->min(1)->max(200), 1, 100) } })->strict();
	return *schema;
}

//--- ルート ---

Reply list_definitions(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, all_roles());
	Json items = Json::array();
	{
		auto stmt = db.prepare(db::select_from(db::domains()) + " WHERE \"domains\".\"project_id\" = ?");
		stmt.bind_all(pid);
		stmt.for_each([&](const db::Row& row) { items.push_back(db::read_row(row, db::domains())); });
	}
	Json scenes = Json::array();
	{
		auto stmt = db.prepare("SELECT \"id\", \"name\" FROM \"layouts\" WHERE (\"layouts\".\"project_id\" = ? AND \"layouts\".\"deleted_at\" IS NULL)");
		stmt.bind_all(pid);
		stmt.for_each([&](const db::Row& row) { scenes.push_back(Json{ { "id", std::string(row.text(0)) }, { "name", std::string(row.text(1)) } }); });
	}
	Json requirements = Json::array();
	{
		auto stmt = db.prepare("SELECT \"id\", \"code\", \"title\" FROM \"specs\" WHERE (\"specs\".\"project_id\" = ? AND \"specs\".\"deleted_at\" IS NULL)");
		stmt.bind_all(pid);
		stmt.for_each([&](const db::Row& row) {
			requirements.push_back(Json{ { "id", std::string(row.text(0)) }, { "code", std::string(row.text(1)) }, { "title", std::string(row.text(2)) } });
		});
	}
	Json links = Json::array();
	{
		auto stmt = db.prepare("SELECT \"spec_targets\".\"spec_id\", \"spec_targets\".\"ref_id\" FROM \"spec_targets\" "
			"INNER JOIN \"specs\" ON \"spec_targets\".\"spec_id\" = \"specs\".\"id\" "
			"WHERE (\"specs\".\"project_id\" = ? AND \"specs\".\"deleted_at\" IS NULL AND \"spec_targets\".\"kind\" = ?)");
		stmt.bind_all(pid, "domain");
		stmt.for_each([&](const db::Row& row) {
			links.push_back(Json{ { "specId", std::string(row.text(0)) }, { "domainId", std::string(row.text(1)) } });
		});
	}
	Json memberships = Json::array();
	for (const auto& m : read_memberships(db, pid)) memberships.push_back(Json{ { "coreId", m.core_id }, { "businessId", m.business_id } });
	Json body = Json::object();
	body["items"] = std::move(items);
	body["scenes"] = std::move(scenes);
	body["requirements"] = std::move(requirements);
	body["links"] = std::move(links);
	body["memberships"] = std::move(memberships);
	return json_reply(body);
}

Reply assign_selection(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(require_role(db, pid, all_roles()), definer_roles());
	enforce_body_limit(ctx, 16384);
	const auto body = request_json(ctx);
	const auto parsed = zod::safe_parse(business_selection_schema(), body ? &*body : nullptr);
	if (!parsed.success()) throw AppError::bad_request("business_selection_required");
	const std::string did = path_param(ctx, "did");
	std::vector<std::string> ids;
	for (const Json& id : parsed.data->at("businessIds")) ids.push_back(id.get<std::string>());
	assign_business_domains(db, pid, did, ids);
	record_audit(db, { pid, "domain.business.assign", "domain", did, Json{ { "businessIds", parsed.data->at("businessIds") } } });
	return json_reply(Json{ { "assigned", true } });
}

Reply assign_one(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(require_role(db, pid, all_roles()), definer_roles());
	const std::string did = path_param(ctx, "did");
	const std::string bid = path_param(ctx, "bid");
	assign_business_domains(db, pid, did, { bid });
	//parent_id は書き換えず所属に積むだけなので、監査も所属先として残す
	record_audit(db, { pid, "domain.business.assign", "domain", bid, Json{ { "coreId", did } } });
	return json_reply(Json{ { "assigned", true } });
}

Reply link_requirement(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(require_role(db, pid, all_roles()), definer_roles());
	const std::string did = path_param(ctx, "did");
	const std::string sid = path_param(ctx, "sid");
	const auto body = request_json(ctx);
	const Json* linked = body && body->is_object() ? field(*body, "linked") : nullptr;
	if (!linked || !linked->is_boolean()) throw AppError::bad_request("linked_boolean_required");
	std::optional<std::optional<std::string>> domain_kind;
	{
		auto stmt = db.prepare("SELECT \"definition_kind\" FROM \"domains\" WHERE (\"domains\".\"id\" = ? AND \"domains\".\"project_id\" = ?) LIMIT ?");
		stmt.bind_all(did, pid, 1);
		domain_kind = stmt.first([](const db::Row& row) { return row.optional_text(0); });
	}
	bool spec = false;
	{
		auto stmt = db.prepare("SELECT \"id\" FROM \"specs\" WHERE (\"specs\".\"id\" = ? AND \"specs\".\"project_id\" = ? AND \"specs\".\"deleted_at\" IS NULL) LIMIT ?");
		stmt.bind_all(sid, pid, 1);
		spec = stmt.first([](const db::Row&) { return true; }).has_value();
	}
	if (!domain_kind || !spec) throw AppError::not_found("domain_or_requirement_not_found");
	//if (!domain.definitionKind): null と空文字は未定義
	if (!*domain_kind || (*domain_kind)->empty()) throw AppError::conflict("define_domain_before_requirement_link");
	const bool on = linked->get<bool>();
	if (on) {
		auto insert = db.prepare("INSERT INTO \"spec_targets\" (\"id\", \"spec_id\", \"kind\", \"ref_id\") VALUES (DEFAULT, ?, ?, ?) ON CONFLICT DO NOTHING");
		insert.bind_all(sid, "domain", did);
		insert.run();
	} else {
		auto del = db.prepare("DELETE FROM \"spec_targets\" WHERE (\"spec_targets\".\"spec_id\" = ? AND \"spec_targets\".\"kind\" = ? AND \"spec_targets\".\"ref_id\" = ?)");
		del.bind_all(sid, "domain", did);
		del.run();
	}
	record_audit(db, { pid, "domain.requirement.link", "domain", did, Json{ { "specId", sid }, { "linked", on } } });
	return json_reply(Json{ { "linked", on } });
}

}

std::vector<portus::RouteDef> domain_definition_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string base = "/api/projects/{pid}/domain-definitions";
	r.emplace_back("GET", base, [&app](RequestContext& ctx) { return list_definitions(app, ctx); });
	r.emplace_back("POST", base + "/{did}/business-domains", [&app](RequestContext& ctx) { return assign_selection(app, ctx); });
	r.emplace_back("POST", base + "/{did}/business-domains/{bid}", [&app](RequestContext& ctx) { return assign_one(app, ctx); });
	r.emplace_back("PUT", base + "/{did}/requirements/{sid}", [&app](RequestContext& ctx) { return link_requirement(app, ctx); });
	return r;
}

}
