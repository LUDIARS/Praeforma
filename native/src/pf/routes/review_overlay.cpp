// Domain: live-review
#include "pf/routes/review_overlay.hpp"
#include "pf/routes/scene_editor.hpp"
#include "pf/routes/ux_design.hpp"
#include "pf/routes/project_rows.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/text/collate.hpp"
#include "lapilli/text.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <openssl/evp.h>

namespace pf::routes {
namespace {
using namespace pf::db;
using namespace pf::http;
using lapilli::Json;
using portus::RequestContext;

std::string str(const Json& v) {
	return v.is_string() ? v.get<std::string>() : "";
}

Json pick(const Json& row, std::initializer_list<const char*> keys) {
	auto out = Json::object();
	for (auto k : keys)
		out[k] = row.at(k);
	return out;
}

Json canonical(const Json& v) {
	if (v.is_array()) {
		auto out = Json::array();
		for (const auto& item : v)
			out.push_back(canonical(item));
		return out;
	}
	if (!v.is_object())
		return v;
	std::vector<std::string> keys;
	for (const auto& [key, _] : v.items())
		keys.push_back(key);
	std::stable_sort(keys.begin(), keys.end(),
					 [](const auto& a, const auto& b) { return text::js_locale_compare(a, b, text::Locale::en_US) < 0; });
	auto out = Json::object();
	for (const auto& key : keys)
		out[key] = canonical(v.at(key));
	return out;
}

std::string sha256_hex(std::string_view text) {
	unsigned char hash[EVP_MAX_MD_SIZE];
	unsigned int length = 0;
	if (EVP_Digest(text.data(), text.size(), hash, &length, EVP_sha256(), nullptr) != 1)
		throw std::runtime_error("sha256 failed");
	static const char* hex = "0123456789abcdef";
	std::string out;
	for (unsigned int i = 0; i < length; ++i) {
		out += hex[hash[i] >> 4];
		out += hex[hash[i] & 15];
	}
	return out;
}

std::string digest(const Json& value) {
	return sha256_hex(lapilli::json::stringify(canonical(value)));
}

Json manifest(Connection& db, const Json& project, const std::string& pid) {
	const auto rows = project_rows(db, specs(), pid, "project_id=? AND deleted_at IS NULL ORDER BY id");
	const auto targets = related_rows(db, spec_targets(), "spec_id", rows, " ORDER BY spec_id,kind,ref_id");
	const auto checks = related_rows(db, spec_acceptance(), "spec_id", rows, " ORDER BY spec_id,ordinal,id");
	const auto docs = project_rows(db, scene_documents(), pid, "project_id=? ORDER BY layout_id");
	const auto ls = project_rows(db, layouts(), pid, "project_id=? ORDER BY id");
	const auto scenarios = project_rows(db, ux_scenarios(), pid, "project_id=? ORDER BY id");
	auto scenes = Json::array(), materials = Json::array(), subjects = Json::array();
	for (const auto& l : ls) {
		if (!l.at("deletedAt").is_null())
			continue;
		const auto doc =
			std::find_if(docs.begin(), docs.end(), [&](const auto& d) { return d.at("layoutId") == l.at("id"); });
		scenes.push_back(Json{
			{"layout", l}, {"document", doc == docs.end() ? seed_scene(db, pid, str(l.at("id")), str(l.at("name"))) : *doc}});
	}
	for (const auto& s : rows) {
		auto refs = Json::array(), acceptance = Json::array(), selected = Json::array();
		for (const auto& t : targets)
			if (t.at("specId") == s.at("id"))
				refs.push_back(t);
		for (const auto& c : checks)
			if (c.at("specId") == s.at("id"))
				acceptance.push_back(c);
		Json material{{"spec", s}, {"targets", refs}, {"acceptance", acceptance}};
		materials.push_back(material);
		if (s.at("status") == "obsolete")
			continue;
		for (const auto& scene : scenes) {
			if (refs.empty() || std::any_of(refs.begin(), refs.end(), [&](const Json& ref) {
					return ref.at("kind") == "layout" && ref.at("refId") == scene.at("layout").at("id");
				}))
				selected.push_back(scene);
		}
		material["scenes"] = selected;
		subjects.push_back(Json{{"kind", "spec"},
								{"id", s.at("id")},
								{"title", str(s.at("code")) + " " + str(s.at("title"))},
								{"revision", digest(material)},
								{"description", str(s.at("description"))}});
	}
	for (const auto& s : scenarios) {
		const auto id = str(s.at("id"));
		const auto canvas = project_rows(db, ux_canvases(), id, "scenario_id=? LIMIT 1");
		const auto uses = project_rows(db, ux_use_cases(), id, "scenario_id=? ORDER BY ordinal,id");
		if (canvas.empty())
			throw AppError::not_found("ux_canvas_not_found");
		std::set<std::string> linked;
		for (const auto& f : canvas.at(0).at("frames"))
			if (f.contains("scene_ref") && f.at("scene_ref").is_object())
				linked.insert(str(f.at("scene_ref").at("layout_id")));
		auto selected = Json::array(), linked_layouts = Json::array();
		for (const auto& m : scenes)
			if (linked.contains(str(m.at("layout").at("id"))))
				selected.push_back(m);
		for (const auto& l : ls)
			if (linked.contains(str(l.at("id"))))
				linked_layouts.push_back(l);
		const Json workspace{{"scenario", s}, {"useCases", uses}, {"canvas", canvas.at(0)}};
		const auto revision = digest(
			Json{{"workspace", workspace}, {"specifications", materials}, {"scenes", selected}, {"layouts", linked_layouts}});
		std::string description;
		for (auto key : {"experience", "goal", "visualDirection", "successOutcome"}) {
			const auto value = str(s.at(key));
			if (!value.empty())
				description += (description.empty() ? "" : "\n") + value;
		}
		subjects.push_back(Json{
			{"kind", "scenario"}, {"id", id}, {"title", s.at("name")}, {"revision", revision}, {"description", description}});
	}
	return Json{{"projectId", pid}, {"teamId", project.at("orgId")}, {"subjects", subjects}};
}

// レビュー表示で必要な集計値だけを取り出す。
Json run_summary(Connection& db, const std::string& pid) {
	const auto runs = project_rows(db, acceptance_runs(), pid, "project_id=? ORDER BY started_at");
	auto counts = Json::object();
	Json latest;
	for (const auto& r : runs) {
		const auto status = str(r.at("status"));
		counts[status] = counts.value(status, 0) + 1;
		if (latest.is_null() || r.at("startedAt") > latest.at("startedAt") ||
			(r.at("startedAt") == latest.at("startedAt") &&
			 lapilli::text::js_compare(str(r.at("id")), str(latest.at("id"))) > 0))
			latest = pick(r, {"id", "status", "startedAt", "finishedAt"});
	}
	Json tally{{"total", 0}, {"passed", 0}, {"failed", 0}, {"blocked", 0}, {"pending", 0}};
	if (!latest.is_null()) {
		latest["version"] = nullptr;
		auto q = db.prepare("SELECT status FROM acceptance_results WHERE run_id=?");
		q.bind_all(str(latest.at("id")));
		q.for_each([&](const Row& row) {
			const auto s = row.text(0);
			const auto key = s == "pass" ? "passed" : s == "fail" ? "failed" : s == "error" ? "blocked" : "pending";
			tally[key] = tally.at(key).get<int>() + 1;
			tally["total"] = tally.at("total").get<int>() + 1;
		});
	}
	auto version = db.prepare("SELECT concat_ws('.',major,minor,patch) FROM spec_version_heads WHERE project_id=?");
	version.bind_all(pid);
	return Json{{"projectId", pid},
				{"runs", Json{{"total", runs.size()}, {"byStatus", counts}}},
				{"latestRun", latest},
				{"results", tally},
				{"specVersion", version.first([](const Row& r) { return std::string(r.text(0)); }).value_or("0.0.0")}};
}

Json snapshot(Connection& db, const Json& project, const std::string& pid, const std::string& lid) {
	Json scene;
	if (!lid.empty()) {
		auto q = db.prepare("SELECT name FROM layouts WHERE id=? AND project_id=? AND deleted_at IS NULL LIMIT 1");
		q.bind_all(lid, pid);
		const auto name = q.first([](const Row& row) { return std::string(row.text(0)); });
		if (!name)
			throw AppError::not_found("scene_not_found");
		scene = Json{{"id", lid}, {"name", *name}, {"canvas", scene_document(db, pid, lid, *name).at("canvas")}};
	}
	const auto rows = project_rows(db, specs(), pid, "project_id=? AND deleted_at IS NULL ORDER BY code");
	const auto targets = related_rows(db, spec_targets(), "spec_id", rows);
	auto requirements = Json::array(), scenarios = Json::array();
	for (const auto& s : rows) {
		bool any = false, match = false;
		for (const auto& t : targets)
			if (t.at("specId") == s.at("id")) {
				any = true;
				if (t.at("kind") == "layout" && t.at("refId") == lid)
					match = true;
			}
		if (lid.empty() || !any || match)
			requirements.push_back(pick(s, {"id", "code", "title", "description", "status", "version"}));
	}
	auto query = db.prepare("SELECT s.id,c.frames FROM ux_scenarios s JOIN ux_canvases c ON c.scenario_id=s.id WHERE "
							"s.project_id=? ORDER BY s.name");
	query.bind_all(pid);
	std::vector<std::string> ids;
	query.for_each([&](const Row& r) {
		if (!lid.empty()) {
			const auto frames = lapilli::json::parse(std::string(r.text(1)));
			if (std::none_of(frames.begin(), frames.end(), [&](const Json& f) {
					return f.contains("scene_ref") && f.at("scene_ref").is_object() &&
						   f.at("scene_ref").value("layout_id", "") == lid;
				}))
				return;
		}
		ids.emplace_back(r.text(0));
	});
	for (const auto& id : ids) {
		const auto workspace = review_workspace(db, pid, id);
		auto scenario = pick(workspace.at("scenario"), {"id", "name", "category", "experience", "visualDirection", "goal",
														"successOutcome", "revision"});
		scenario["canvas"] = workspace.at("canvas");
		auto evidence = Json::array();
		for (const auto& e : workspace.at("evidence"))
			evidence.push_back(
				pick(e, {"targetKind", "targetId", "kind", "status", "sourceRef", "sourceRevision", "isStale"}));
		scenario["evidence"] = evidence;
		scenarios.push_back(std::move(scenario));
	}
	auto implementation = actio_implementation(pid, str(project.at("orgId")), requirements, scenarios);
	return Json{{"projectId", pid},
				{"teamId", project.at("orgId")},
				{"projectName", project.at("name")},
				{"scene", scene},
				{"scenarios", scenarios},
				{"implementation", implementation},
				{"specs", requirements},
				{"acceptance", run_summary(db, pid)}};
}
} // namespace

std::vector<portus::RouteDef> review_overlay_routes(const AppContext& app) {
	std::vector<portus::RouteDef> routes;
	for (bool index : {false, true}) {
		const std::string base = "/api/projects/{pid}/review-overlay";
		routes.emplace_back("GET", index ? base + "/manifest" : base, [&app, index](RequestContext& ctx) {
			auto lease = open_db(app);
			const auto pid = path_param(ctx, "pid");
			require_role(*lease, pid, all_roles());
			const auto projects_found = project_rows(*lease, projects(), pid, "id=? AND deleted_at IS NULL LIMIT 1");
			if (projects_found.empty())
				throw AppError::not_found(index ? "not_found" : "project_not_found");
			const auto& project = projects_found.at(0);
			if (index)
				return json_reply(manifest(*lease, project, pid));
			const auto data = snapshot(*lease, project, pid, query_param(ctx, "layout_id"));
			if (query_param(ctx, "format") != "tela")
				return json_reply(data);
			return json_reply(
				Json{{"telaDocument", review_tela(data, query_param(ctx, "frame_id"))},
					 {"sceneName", data.at("scene").is_null() ? data.at("projectName") : data.at("scene").at("name")}});
		});
	}
	return routes;
}
} // namespace pf::routes
