// Domain: spec-authoring
#include "pf/routes/definition_todos.hpp"
#include <algorithm>
#include <array>
#include <set>
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/project_rows.hpp"
#include "pf/text/collate.hpp"

namespace pf::routes {
namespace {
using lapilli::Json;
using namespace pf::http;
using namespace pf::db;

Json definition_todos(Connection& db, const std::string& pid) {
	//Node は削除済みでも存在さえすれば対象にする。
	auto project = db.prepare("SELECT id FROM projects WHERE id=? LIMIT 1");
	project.bind_all(pid);
	if (!project.first([](const Row&) { return true; })) throw AppError::not_found("project_not_found");
	const auto rows = project_rows(db, domains(), pid);
	std::set<std::string> cores, linked, populated;
	for (const auto& d : rows)
		if (d.at("definitionKind") == "core") cores.insert(d.at("id").get<std::string>());

	//domainRelations は旧 parent_id も core → business なら所属として数える。
	for (const auto& d : rows) {
		if (d.at("definitionKind") != "business" || d.at("parentId").is_null()) continue;
		const auto parent = d.at("parentId").get<std::string>();
		if (!parent.empty() && cores.contains(parent)) {
			populated.insert(parent);
			linked.insert(d.at("id").get<std::string>());
		}
	}
	auto memberships = db.prepare("SELECT m.core_id,m.business_id FROM domain_memberships m "
		"JOIN domains c ON c.id=m.core_id AND c.project_id=m.project_id "
		"JOIN domains b ON b.id=m.business_id AND b.project_id=m.project_id "
		"WHERE m.project_id=? AND c.definition_kind='core' AND b.definition_kind='business'");
	memberships.bind_all(pid);
	memberships.for_each([&](const Row& row) {
		populated.emplace(row.text(0));
		linked.emplace(row.text(1));
	});

	const std::array<std::string,4> kind = {"missing-core","unclassified-domain","unlinked-business","empty-core"};
	const std::array<std::string,4> evidence = {
		"コアドメインが 1 件も定義されていません。体験の中心になるコアを定義し、ビジネスドメインをつなげます。",
		"コアかビジネスかの分類が未定義です。",
		"どのコアドメインにも属していません。",
		"このコアに属するビジネスドメインがありません。"
	};
	std::array<std::vector<Json>,4> buckets;
	const auto add = [&](int index, const std::string& id, const Json& name) {
		buckets[index].push_back(Json{{"ref","pf:"+pid+":"+kind[index]+":"+id},{"kind",kind[index]},
			{"name",name},{"domainId",index ? Json(id) : Json(nullptr)},{"evidence",evidence[index]}});
	};
	if (cores.empty()) add(0,pid,"コアドメイン");
	for (const auto& d : rows) {
		const auto id = d.at("id").get<std::string>();
		const auto& type = d.at("definitionKind");
		if (type.is_null()) add(1,id,d.at("name"));
		else if (type == "business" && !linked.contains(id)) add(2,id,d.at("name"));
		else if (type == "core" && !populated.contains(id)) add(3,id,d.at("name"));
	}
	auto items = Json::array();
	for (auto& group : buckets) {
		std::stable_sort(group.begin(),group.end(),[](const Json& a,const Json& b) {
			for (const auto* key : {"name","ref"}) {
				const auto cmp = text::js_locale_compare(a.at(key).get<std::string>(),b.at(key).get<std::string>(),text::Locale::en_US);
				if (cmp) return cmp < 0;
			}
			return false;
		});
		for (auto& item : group) items.push_back(std::move(item));
	}
	return Json{{"items",std::move(items)}};
}
}

std::vector<portus::RouteDef> definition_todos_routes(const AppContext& app) {
	std::vector<portus::RouteDef> routes;
	routes.emplace_back("GET","/api/projects/{pid}/ux-design/definition-todos",[&app](portus::RequestContext& ctx) {
		auto lease = open_db(app);
		const auto pid = path_param(ctx,"pid");
		require_role(*lease,pid,all_roles());
		return json_reply(definition_todos(*lease,pid));
	});
	return routes;
}
}
