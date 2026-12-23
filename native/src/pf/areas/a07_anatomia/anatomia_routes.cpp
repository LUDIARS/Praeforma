//routes/anatomia.ts: Anatomia (正本) のドメイン一覧との突合と、解析シーンからの登録候補
//  Anatomia を待つ間は DB の接続を持たない (Node 版も問い合わせごとに借りて返す)
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "pf/anatomia/client.hpp"
#include "pf/areas/a07_anatomia/routes.hpp"
#include "pf/areas/a07_anatomia/scenes.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"

namespace pf::areas::a07 {

using lapilli::Json;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

const std::vector<std::string>& edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner" };
	return roles;
}

const std::string& bindable(const std::string& value) {
	if (value.find('\0') != std::string::npos) throw std::runtime_error("invalid byte sequence for encoding \"UTF8\": 0x00");
	return value;
}

namespace {

//役割を確かめ、project に設定した Anatomia の repo を返す (削除済みの project も見る)
std::string authorized_repo(const AppContext& app, const std::string& pid, const std::vector<std::string>& roles) {
	auto db = open_db(app);
	require_role(*db, pid, roles);
	auto stmt = db->prepare("SELECT \"anatomia_repo\" FROM \"projects\" WHERE \"projects\".\"id\" = ? LIMIT ?");
	stmt.bind_all(pid, 1);
	const auto repo = stmt.first([](const db::Row& row) { return row.optional_text(0); });
	if (!repo) throw AppError::not_found("project_not_found");
	if (!*repo || (*repo)->empty()) throw AppError("anatomia_repo_unset", 409);
	return **repo;
}

struct DomainRow {
	std::string id, name;
	std::optional<std::string> anatomia_domain;
	bool linked() const { return anatomia_domain && !anatomia_domain->empty(); }
};

std::vector<DomainRow> load_domains(db::Connection& db, const std::string& pid, const char* order) {
	auto stmt = db.prepare(std::string("SELECT \"id\", \"name\", \"anatomia_domain\" FROM \"domains\" WHERE \"domains\".\"project_id\" = ?") + order);
	stmt.bind_all(pid);
	std::vector<DomainRow> out;
	stmt.for_each([&](const db::Row& row) { out.push_back({ std::string(row.text(0)), std::string(row.text(1)), row.optional_text(2) }); });
	return out;
}

Json or_null(const std::optional<std::string>& value) { return value ? Json(*value) : Json(nullptr); }

Reply list_domains(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid");
	const std::string repo = authorized_repo(app, pid, all_roles());
	const auto domains = anatomia::fetch_domains(repo);
	Json catalog = Json::array();
	for (const auto& d : domains)
		catalog.push_back(Json{ { "name", d.name }, { "description", or_null(d.description) }, { "implementorCount", d.implementor_count } });
	Json matches = Json::array();
	auto db = open_db(app);
	for (const auto& d : load_domains(*db, pid, " ORDER BY \"domains\".\"name\" asc")) {
		const auto match = d.linked() ? anatomia::Match{ d.anatomia_domain, {} } : anatomia::match_domain(d.name, domains);
		Json row = Json::object();
		row["domain_id"] = d.id;
		row["name"] = d.name;
		row["anatomia_domain"] = or_null(d.anatomia_domain);
		row["linked"] = d.linked();
		row["exact"] = or_null(match.exact);
		row["candidates"] = Json::array();
		for (const auto& name : match.candidates) row["candidates"].push_back(name);
		matches.push_back(std::move(row));
	}
	Json body = Json::object();
	body["repo"] = repo;
	body["catalog"] = std::move(catalog);
	body["matches"] = std::move(matches);
	return json_reply(body);
}

Reply scene_proposals(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid");
	const std::string repo = authorized_repo(app, pid, all_roles());
	const Json payload = fetch_scenes(repo);
	std::map<std::string, std::string> registered;
	{
		auto db = open_db(app);
		auto stmt = db->prepare("SELECT \"id\", \"anatomia_scene_id\" FROM \"layouts\" WHERE (\"layouts\".\"project_id\" = ? "
			"AND \"layouts\".\"deleted_at\" IS NULL AND \"layouts\".\"anatomia_scene_id\" IS NOT NULL)");
		stmt.bind_all(pid);
		stmt.for_each([&](const db::Row& row) { registered[std::string(row.text(1))] = std::string(row.text(0)); });
	}
	Json body = Json::object();
	body["repo"] = repo;
	const Json proposals = to_scene_proposals(payload, registered);
	for (const auto& [key, value] : proposals.items()) body[key] = value;
	return json_reply(body);
}

//同名で一致したものだけ anatomia_domain を埋める (すでにあるものは上書きしない)
Reply match_domains(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid");
	const auto catalog = anatomia::fetch_domains(authorized_repo(app, pid, edit_roles()));
	auto db = open_db(app);
	Json linked = Json::array();
	for (const auto& d : load_domains(*db, pid, "")) {
		if (d.linked()) continue;
		const auto match = anatomia::match_domain(d.name, catalog);
		if (!match.exact) continue;
		auto update = db->prepare("UPDATE \"domains\" SET \"anatomia_domain\" = ?, \"updated_at\" = ? WHERE \"domains\".\"id\" = ?");
		update.bind_all(bindable(*match.exact), now_timestamp(), d.id);
		update.run();
		linked.push_back(Json{ { "domain_id", d.id }, { "anatomia_domain", *match.exact } });
	}
	const Json result{ { "linked", std::move(linked) } };
	record_audit(*db, { pid, "domain.anatomia_match", "project", pid, result });
	return json_reply(result);
}

}

std::vector<portus::RouteDef> anatomia_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string base = "/api/projects/{pid}/anatomia";
	r.emplace_back("GET", base + "/domains", [&app](RequestContext& ctx) { return list_domains(app, ctx); });
	r.emplace_back("GET", base + "/scene-proposals", [&app](RequestContext& ctx) { return scene_proposals(app, ctx); });
	r.emplace_back("POST", base + "/match", [&app](RequestContext& ctx) { return match_domains(app, ctx); });
	return r;
}

}
