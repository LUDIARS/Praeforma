// Domain: concept-sheet
#include "pf/areas/a03_concept_sheets/material.hpp"

#include <algorithm>
#include <set>

#include "lapilli/text.hpp"
#include "pf/areas/a03_concept_sheets/js_value.hpp"
#include "pf/areas/a03_concept_sheets/store.hpp"
#include "pf/http/app_error.hpp"
#include "pf/numeric.hpp"
#include "pf/routes/generation.hpp"
#include "pf/text/collate.hpp"

namespace pf::concept_sheets {

using db::Connection;
using http::AppError;

namespace {

constexpr int kSpecMaterialMax = 100;

std::string sha256(const Json& value) { return routes::generation::digest(lapilli::json::stringify(value)); }

std::string cell(const db::Row& row, int column) { return std::string(row.text(column)); }

}

Material read_material(Connection& db, const std::string& project_id) {
	Material m;
	auto project = db.prepare("SELECT \"name\", \"ux_target\", \"ux_experience\", \"ux_story\", \"ux_emotions\", \"ux_design\", \"ux_goal\", "
		"\"ux_catchcopy\", \"ux_goal_revision\" FROM \"projects\" WHERE (\"id\" = ? AND \"deleted_at\" IS NULL) LIMIT ?");
	project.bind_all(project_id, 1);
	const auto found = project.first([&](const db::Row& row) {
		m.project_name = cell(row, 0);
		m.ux = Json::object();
		int at = 1;
		for (const char* key : { "target", "experience", "story", "emotions", "design", "goal" }) m.ux[key] = cell(row, at++);
		m.catchcopy = cell(row, 7);
		m.revision = to_int64(cell(row, 8));
		return true;
	});
	if (!found) throw AppError::not_found("project_not_found");

	auto domains = db.prepare("SELECT \"name\", \"definition_value\" FROM \"domains\" WHERE (\"project_id\" = ? AND \"definition_kind\" = 'core')");
	domains.bind_all(project_id);
	std::vector<std::pair<std::string, std::string>> cores;
	domains.for_each([&](const db::Row& row) { cores.emplace_back(cell(row, 0), cell(row, 1)); });
	std::stable_sort(cores.begin(), cores.end(), [](const auto& a, const auto& b) {
		return text::js_locale_compare(a.first, b.first, text::Locale::en_US) < 0;
	});
	m.cores = Json::array();
	for (auto& [name, value] : cores) m.cores.push_back(Json{ { "name", name }, { "value", value } });

	auto constraints = db.prepare("SELECT \"title\", \"detail\" FROM \"project_constraints\" WHERE (\"project_id\" = ? AND \"kind\" = 'planning') "
		"ORDER BY \"created_at\" asc, \"id\" asc");
	constraints.bind_all(project_id);
	m.planning_constraints = Json::array();
	constraints.for_each([&](const db::Row& row) { m.planning_constraints.push_back(Json{ { "title", cell(row, 0) }, { "detail", cell(row, 1) } }); });

	auto specs = db.prepare("SELECT \"title\", \"category\", \"status\" FROM \"specs\" WHERE (\"project_id\" = ? AND \"deleted_at\" IS NULL) "
		"ORDER BY \"code\" asc, \"id\" asc LIMIT ?");
	specs.bind_all(project_id, kSpecMaterialMax);
	m.specs = Json::array();
	specs.for_each([&](const db::Row& row) {
		m.specs.push_back(Json{ { "title", cell(row, 0) }, { "category", cell(row, 1) }, { "status", cell(row, 2) } });
	});
	m.spec_digest = sha256(m.specs);
	Json basis = Json::array();
	basis.push_back(m.project_name);
	basis.push_back(m.catchcopy);
	basis.push_back(m.ux);
	basis.push_back(m.cores);
	basis.push_back(m.planning_constraints);
	m.digest = sha256(basis);
	return m;
}

void assert_material_present(const Material& m) {
	const auto present = [](const std::string& text) { return !lapilli::text::js_trim(text).empty(); };
	if (present(m.catchcopy)) return;
	//かかわる感情 (emotions) だけでは作らない
	for (const char* key : { "target", "story", "experience", "design", "goal" })
		if (present(m.ux.at(key).get_ref<const std::string&>())) return;
	throw AppError("concept_sheet_ux_empty", 422);
}

FreshnessBasis read_freshness_basis(Connection& db, const std::string& project_id, const Json& refs) {
	const Material material = read_material(db, project_id);
	FreshnessBasis basis{ material.digest, material.spec_digest, {} };
	std::set<std::string> ids;
	for (const Json& ref : refs) {
		const Json* id = prop(ref, "visualId");
		if (id && id->is_string()) ids.insert(id->get<std::string>());
	}
	if (ids.empty()) return basis;
	std::string marks = "?";
	for (std::size_t i = 1; i < ids.size(); ++i) marks += ",?";
	auto stmt = db.prepare("SELECT \"id\", \"kind\", \"label\", \"note\", \"deleted_at\" FROM \"project_visuals\" WHERE (\"project_id\" = ? AND \"id\" IN (" + marks + "))");
	stmt.bind_all(project_id);
	int at = 2;
	for (const std::string& id : ids) stmt.bind_text(at++, id);
	stmt.for_each([&](const db::Row& row) { basis.visuals[cell(row, 0)] = { cell(row, 1), cell(row, 2), cell(row, 3), !row.is_null(4) }; });
	return basis;
}

const char* freshness_of(const Json* source, const Json& refs, const FreshnessBasis& basis) {
	//specDigest の無い版 (仕様を材料にする前に作ったもの) は古い
	if (!same_text(prop(source, "uxDigest"), basis.ux_digest) || !same_text(prop(source, "specDigest"), basis.spec_digest)) return "outdated";
	for (const Json& ref : refs) {
		const Json* id = prop(ref, "visualId");
		const auto now = id && id->is_string() ? basis.visuals.find(id->get<std::string>()) : basis.visuals.end();
		if (now == basis.visuals.end() || now->second.deleted || !same_text(prop(ref, "kind"), now->second.kind) ||
			!same_text(prop(ref, "label"), now->second.label) || !same_text(prop(ref, "note"), now->second.note)) return "outdated";
	}
	return "current";
}

Json all_visual_refs(const std::vector<Json>& rows) {
	Json out = Json::array();
	for (const Json& row : rows)
		for (const Json& ref : array_or_empty(prop(prop(row, "payload"), "visualRefs"))) out.push_back(ref);
	return out;
}

std::vector<std::string> find_outdated_auto_sheets(Connection& db, const std::string& project_id) {
	const auto rows = list_auto_update_sheet_rows(db, project_id);
	std::vector<std::string> out;
	if (rows.empty()) return out;
	const auto basis = read_freshness_basis(db, project_id, all_visual_refs(rows));
	for (const Json& row : rows) {
		const Json* payload = prop(row, "payload");
		if (std::string_view(freshness_of(prop(payload, "source"), array_or_empty(prop(payload, "visualRefs")), basis)) == "outdated")
			out.push_back(row.at("id").get<std::string>());
	}
	return out;
}

std::vector<std::string> find_projects_with_outdated_auto_sheets(Connection& db) {
	std::vector<std::string> projects;
	for (const Json& row : list_auto_update_sheet_rows(db, std::nullopt)) {
		const std::string id = row.at("projectId").get<std::string>();
		if (std::find(projects.begin(), projects.end(), id) == projects.end()) projects.push_back(id);
	}
	std::vector<std::string> outdated;
	for (const std::string& id : projects) {
		try {
			if (!find_outdated_auto_sheets(db, id).empty()) outdated.push_back(id);
		} catch (const AppError& e) {
			if (e.status() != 404) throw;
		}
	}
	return outdated;
}

}
