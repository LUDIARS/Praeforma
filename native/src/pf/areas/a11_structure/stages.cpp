// Domain: spec-authoring
#include "pf/areas/a11_structure/stages.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "lapilli/text.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/wait_slots.hpp"
#include "pf/routes/fragment_core.hpp"
#include "pf/routes/generation.hpp"
#include "pf/routes/generation_prompts.hpp"
#include "pf/routes/scene_editor.hpp"
#include "pf/zod/zod.hpp"

namespace pf::structure {

using http::AppError;
using lapilli::Json;

namespace {

constexpr std::size_t kExcerpt = 100;
constexpr std::size_t kChanges = 100;

AppError too_large() { return AppError("reconstruction_material_too_large", 413); }

std::size_t size_of(const Json& object, const char* key) {
	const auto it = object.find(key);
	return it == object.end() || it->is_null() ? 0 : it->size();
}

//仕様の番号 → それを書き換える changes の index
std::map<std::string, std::vector<std::size_t>> touched_specs(const Json& plan) {
	std::map<std::string, std::vector<std::size_t>> out;
	std::size_t index = 0;
	for (const Json& change : plan.at("changes")) {
		if (const auto id = change.find("specId"); id != change.end() && id->is_string())
			out[id->get<std::string>()].push_back(index);
		++index;
	}
	return out;
}

Json touched_by(const Json& scene, const std::map<std::string, std::vector<std::size_t>>& specs) {
	std::set<std::size_t> found;
	for (const Json& spec : scene.at("specs"))
		if (const auto it = specs.find(spec.at("id").get<std::string>()); it != specs.end())
			found.insert(it->second.begin(), it->second.end());
	return Json(found);
}

const Json* find_scene(const Json& map, const std::string& layout) {
	const Json& scenes = map.at("scenes");
	const auto it = std::ranges::find_if(scenes, [&](const Json& scene) { return scene.at("id") == layout; });
	return it == scenes.end() ? nullptr : &*it;
}

}

void require_fragments(const Json& material) {
	if (material.at("fragments").empty())
		throw AppError::bad_request("no_pending_fragments");
}
void require_domains(const Json& material) {
	if (material.at("domains").empty())
		throw AppError::bad_request("domain_required");
}

Json spec_check(db::Connection& db, const std::string& pid) {
	auto stmt = db.prepare("SELECT (SELECT COUNT(*) FROM specs WHERE project_id=? AND deleted_at IS NULL),"
		"(SELECT COUNT(*) FROM domains WHERE project_id=?)");
	stmt.bind_all(pid, pid);
	const auto counts = stmt.first([](const db::Row& row) { return std::pair{ row.number(0), row.number(1) }; }).value();
	if (counts.second == 0)
		throw AppError::bad_request("domain_required");
	if (counts.first > kMaterialItems)
		throw too_large();
	return Json{ { "head", routes::load_spec_head(db, pid) }, { "specs", counts.first }, { "domains", counts.second } };
}

Json load_material(db::Connection& db, const std::string& pid, const std::string& sprint) {
	const Json id = sprint.empty() ? Json() : Json(sprint);
	Json material = routes::load_reconstruction_material(db, pid, &id);
	require_fragments(material);
	if (lapilli::text::js_length(lapilli::json::stringify(material)) > kMaterialLength)
		throw too_large();
	return material;
}

Json fragments_result(const Json& material) {
	Json items = Json::array();
	for (const Json& fragment : material.at("fragments"))
		items.push_back(Json{ { "id", fragment.at("id") }, { "revision", fragment.at("revision") },
			{ "excerpt", lapilli::text::js_slice(fragment.at("content").get_ref<const std::string&>(), 0, kExcerpt) } });
	const std::size_t total = items.size();
	return Json{ { "total", total }, { "items", std::move(items) } };
}

Json propose(const http::AppContext& app, const std::string& pid, const Json& material, const std::atomic<bool>* cancel) {
	namespace generation = routes::generation;
	const std::string input = lapilli::json::stringify(material);
	if (lapilli::text::js_length(input) > kMaterialLength)
		throw too_large();
	const http::LlmSlot slot;
	const std::string raw = generation::run(slot, generation::Mode::reconstruction, routes::prompts::reconstruction + input, app, cancel);
	Json value;
	try {
		value = generation::extract(raw);
	} catch (const AppError&) {
		throw AppError("invalid_reconstruction_response", 502);
	}
	const auto plan = zod::safe_parse(routes::reconstruction_plan_schema(), &value);
	if (!plan.success())
		throw AppError("invalid_reconstruction_response", 502);
	auto lease = http::open_db(app);
	routes::check_reconstruction_plan(material, *plan.data);
	//答えが届いてから保存するまでの間の取消も、案を残さずに止める
	if (cancel && cancel->load())
		throw generation::LlmCancelled();
	return routes::save_reconstruction(*lease, pid, material, *plan.data);
}

Json structure_result(const Json& proposal) {
	const Json& plan = proposal.at("plan");
	Json changes = Json::array();
	for (const Json& change : plan.at("changes")) {
		if (changes.size() == kChanges)
			break;
		const auto spec = change.find("specId");
		changes.push_back(Json{ { "index", changes.size() }, { "spec", spec == change.end() ? Json() : *spec }, { "domain", change.at("domainId") },
			{ "title", change.at("title") }, { "fragments", change.at("fragmentIds").size() } });
	}
	return Json{ { "proposal", proposal.at("id") }, { "changes", std::move(changes) }, { "deferred", size_of(plan, "deferred") },
		{ "rejected", size_of(plan, "rejected") } };
}

Json scene_graph_result(const Json& map, const Json& plan) {
	const auto specs = touched_specs(plan);
	std::set<std::size_t> unplaced;
	for (std::size_t i = 0; i < plan.at("changes").size(); ++i)
		unplaced.insert(i);
	Json scenes = Json::array(), edges = Json::array();
	for (const Json& scene : map.at("scenes")) {
		const Json touched = touched_by(scene, specs);
		for (const Json& index : touched)
			unplaced.erase(index.get<std::size_t>());
		scenes.push_back(Json{ { "id", scene.at("id") }, { "name", scene.at("name") }, { "kind", scene.at("kind") }, { "isDefault", scene.at("isDefault") },
			{ "specs", scene.at("specs").size() }, { "touchedBy", touched }, { "codeScene", scene.at("anatomiaSceneId") == "" ? Json() : scene.at("anatomiaSceneId") }, { "hasCapture", scene.at("hasCapture") } });
		//同じ二つのシーンの間は一つにまとめる。並びは最初の遷移の順
		std::vector<std::pair<Json, int>> targets;
		for (const Json& edge : scene.at("outgoing")) {
			const Json& to = edge.at("toLayoutId");
			const auto it = std::ranges::find(targets, to, &std::pair<Json, int>::first);
			if (it == targets.end())
				targets.emplace_back(to, 1);
			else
				++it->second;
		}
		for (auto& [to, count] : targets)
			edges.push_back(Json{ { "from", scene.at("id") }, { "to", std::move(to) }, { "count", count } });
	}
	return Json{ { "scenes", std::move(scenes) }, { "edges", std::move(edges) }, { "unplaced", unplaced } };
}

Json scene_detail(db::Connection& db, const std::string& pid, const std::string& layout, const Json& map, const Json& plan) {
	const Json* scene = find_scene(map, layout);
	auto stmt = db.prepare("SELECT name,kind,description FROM layouts WHERE id=? AND project_id=? AND deleted_at IS NULL");
	stmt.bind_all(layout, pid);
	const auto basic = stmt.first([](const db::Row& row) {
		return Json{ { "name", std::string(row.text(0)) }, { "kind", std::string(row.text(1)) }, { "description", std::string(row.text(2)) } };
	});
	if (!scene || !basic)
		throw AppError::not_found("scene_not_found");

	Json out = *basic;
	Json specs = Json::array(), outgoing = Json::array();
	for (const Json& spec : scene->at("specs"))
		specs.push_back(Json{ { "id", spec.at("id") }, { "code", spec.at("code") }, { "title", spec.at("title") }, { "via", spec.at("via") } });
	for (const Json& edge : scene->at("outgoing"))
		outgoing.push_back(Json{ { "to", edge.at("toLayoutId") }, { "trigger", edge.at("trigger") }, { "label", edge.at("label").is_null() ? Json("") : edge.at("label") } });
	out["specs"] = std::move(specs);
	out["changes"] = touched_by(*scene, touched_specs(plan));
	out["parts"] = routes::load_required_parts(db, pid, layout);
	out["outgoing"] = std::move(outgoing);
	out["incoming"] = scene->at("incomingCount");

	//配置の本体と画像は読まず、大きさだけを DB で数える
	auto document = db.prepare("SELECT revision,jsonb_array_length(payload->'canvas'->'frames'),jsonb_array_length(payload->'canvas'->'elements') "
		"FROM scene_documents WHERE layout_id=? AND project_id=?");
	document.bind_all(layout, pid);
	auto editor = document.first([](const db::Row& row) {
		return Json{ { "revision", row.number(0) }, { "frames", row.number(1) }, { "elements", row.number(2) } };
	});
	if (!editor) {
		const Json seed = routes::seed_scene(db, pid, layout, out.at("name").get<std::string>()).at("canvas");
		editor = Json{ { "revision", seed.at("revision") }, { "frames", seed.at("frames").size() }, { "elements", seed.at("elements").size() } };
	}
	(*editor)["hasCapture"] = scene->at("hasCapture");
	out["editor"] = std::move(*editor);
	return out;
}

}
