//PUT /domain-definitions/:did (routes/domain-definitions.ts、lib/domain-definition.ts、db/domain-definition-persistence.ts)
//  版 → 場面 → ドメインの種類 → Anatomia の目録 の順に確かめ、保存の SQL でも版と場面をもう一度見る
#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "pf/anatomia/client.hpp"
#include "pf/areas/a07_anatomia/domain_definition_schema.hpp"
#include "pf/areas/a07_anatomia/routes.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::areas::a07 {

using lapilli::Json;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

const zod::Schema& domain_definition_schema() {
	using namespace zod;
	static const auto schema = super_refine(object({
		{ "kind", enum_({ "core", "business" }) },
		{ "value", string()->trim()->min(1)->max(4000) },
		{ "sceneIds", array(string()->min(1), std::nullopt, 200) },
		{ "anatomiaDomain", nullable(string()->min(1)->max(120)) },
		{ "expectedRevision", number()->int_()->min(0)->max(2147483646) },
	})->strict(), [](const Json& value, Context& ctx) {
		std::vector<std::string> ids;
		for (const Json& id : value.at("sceneIds")) ids.push_back(id.get<std::string>());
		std::sort(ids.begin(), ids.end());
		if (std::adjacent_find(ids.begin(), ids.end()) == ids.end()) return;
		ctx.push(Json("sceneIds"));
		ctx.add("duplicate_scene");
		ctx.pop();
	});
	return *schema;
}

namespace {

bool empty(const std::optional<std::string>& value) { return !value || value->empty(); }

void require_live_scenes(db::Connection& db, const std::string& pid, const Json& scene_ids) {
	if (scene_ids.empty()) return;
	std::string marks;
	for (std::size_t i = 0; i < scene_ids.size(); ++i) marks += i ? ", ?" : "?";
	auto stmt = db.prepare("SELECT \"id\" FROM \"layouts\" WHERE (\"layouts\".\"project_id\" = ? AND \"layouts\".\"deleted_at\" IS NULL "
		"AND \"layouts\".\"id\" IN (" + marks + "))");
	stmt.bind_text(1, pid);
	int index = 2;
	for (const Json& id : scene_ids) stmt.bind_text(index++, bindable(id.get_ref<const std::string&>()));
	std::size_t live = 0;
	stmt.for_each([&](const db::Row&) { ++live; });
	if (live != scene_ids.size()) throw AppError::bad_request("scene_not_available");
}

//saveDomainDefinition: project を錠で押さえ、版と場面が確かめたときのままなら書く
void save(db::Connection& db, const std::string& pid, const std::string& did, const Json& input, double revision) {
	std::size_t changed = 0;
	const std::string& value = bindable(input.at("value").get_ref<const std::string&>());
	const std::string scene_ids = lapilli::json::stringify(input.at("sceneIds"));
	const Json& link = input.at("anatomiaDomain");
	routes::in_transaction(db, [&] {
		auto lock = db.prepare("SELECT id FROM projects WHERE id = ? FOR UPDATE");
		lock.bind_all(pid);
		lock.run();
		auto update = db.prepare("UPDATE domains SET definition_kind=?, definition_value=?, definition_scene_ids=?::jsonb, anatomia_domain=?,"
			" definition_revision=?, updated_at=? WHERE id=? AND project_id=? AND definition_revision=?"
			" AND NOT EXISTS (SELECT 1 FROM jsonb_array_elements_text(?::jsonb) AS s(id) LEFT JOIN layouts l"
			" ON l.id=s.id AND l.project_id=domains.project_id AND l.deleted_at IS NULL WHERE l.id IS NULL) RETURNING id");
		update.bind_text(1, input.at("kind").get<std::string>());
		update.bind_text(2, value);
		update.bind_text(3, scene_ids);
		if (link.is_null()) update.bind_null(4); else update.bind_text(4, bindable(link.get_ref<const std::string&>()));
		update.bind_number(5, revision + 1);
		update.bind_text(6, now_timestamp());
		update.bind_text(7, did);
		update.bind_text(8, pid);
		update.bind_number(9, revision);
		update.bind_text(10, scene_ids);
		update.for_each([&](const db::Row&) { ++changed; });
	});
	if (changed != 1) throw AppError::conflict("domain_definition_changed_or_scene_unavailable");
}

struct Before {
	double revision;
	std::optional<std::string> kind, anatomia_domain;
};

Reply save_definition(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid"), did = path_param(ctx, "did");
	Json input;
	double revision = 0;
	std::optional<std::string> repo;	//目録を確かめるときだけ
	{
		auto db = open_db(app);
		routes::require_edit(require_role(*db, pid, all_roles()), edit_roles());
		input = routes::parse_body(ctx, domain_definition_schema(), "bad_domain_definition");
		revision = input.at("expectedRevision").get<double>();
		auto stmt = db->prepare("SELECT \"definition_revision\", \"definition_kind\", \"anatomia_domain\" FROM \"domains\" "
			"WHERE (\"domains\".\"id\" = ? AND \"domains\".\"project_id\" = ?) LIMIT ?");
		stmt.bind_all(bindable(did), pid, 1);
		const auto before = stmt.first([](const db::Row& row) {
			return Before{ std::stod(std::string(row.text(0))), row.optional_text(1), row.optional_text(2) };
		});
		if (!before) throw AppError::not_found("domain_not_found");
		if (before->revision != revision) throw AppError::conflict("domain_definition_revision_conflict");
		require_live_scenes(*db, pid, input.at("sceneIds"));
		if (const Json& link = input.at("anatomiaDomain"); !link.is_null()) {
			if (empty(before->kind) && before->anatomia_domain != link.get<std::string>()) throw AppError::conflict("define_domain_before_anatomia_link");
			auto project = db->prepare("SELECT \"anatomia_repo\" FROM \"projects\" WHERE \"projects\".\"id\" = ? LIMIT ?");
			project.bind_all(pid, 1);
			repo = project.first([](const db::Row& row) { return row.optional_text(0); }).value_or(std::nullopt);
			if (empty(repo)) throw AppError::conflict("anatomia_repo_unset");
		}
	}
	if (repo) {
		const auto catalog = anatomia::fetch_domains(*repo);
		const std::string name = input.at("anatomiaDomain").get<std::string>();
		if (std::none_of(catalog.begin(), catalog.end(), [&](const auto& d) { return d.name == name; })) throw AppError::bad_request("anatomia_domain_not_found");
	}
	auto db = open_db(app);
	save(*db, pid, did, input, revision);
	const Json result{ { "revision", revision + 1 } };
	record_audit(*db, { pid, "domain.definition.update", "domain", did, result });
	return json_reply(result);
}

}

std::vector<portus::RouteDef> domain_definition_save_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	r.emplace_back("PUT", "/api/projects/{pid}/domain-definitions/{did}", [&app](RequestContext& ctx) { return save_definition(app, ctx); });
	return r;
}

}
