// Domain: spec-authoring
#include "pf/areas/a11_structure/compose.hpp"

#include <algorithm>
#include <exception>
#include <set>
#include <stdexcept>
#include <utility>

#include "lapilli/json.hpp"
#include "pf/areas/a11_structure/stages.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/wait_slots.hpp"
#include "pf/routes/scene_map.hpp"

namespace pf::structure {

using http::AppError;
using portus::ChainChange;
using portus::ChainTree;
using portus::UnitEffect;

namespace {

constexpr std::size_t kIdLength = 128;

portus::Json to_portus(const lapilli::Json& value) { return portus::Json::parse(lapilli::json::stringify(value)); }

std::optional<std::string> id_of(const portus::Json& value) {
	if (!value.is_string()) return std::nullopt;
	std::string id = value.as_string();
	if (id.empty() || id.size() > kIdLength || id.find('\0') != std::string::npos) return std::nullopt;
	return id;
}

//段が断った理由 → 定義の error.kind (spec/interface/api/README.md と spec-structure.md)
portus::ChainProblem problem_of(const AppError& e, const std::string& unit_name) {
	static const std::map<std::string, std::string> own = {
		{ "domain_required", "domain-required" },
		{ "no_pending_fragments", "no-pending-fragments" },
		{ "reconstruction_material_too_large", "material-too-large" },
		{ "scene_not_found", "scene-not-found" },
	};
	if (const auto it = own.find(e.error()); it != own.end()) return { it->second, false, std::nullopt };
	if (unit_name != "structure") return { "internal-error", true, std::nullopt };
	const int status = e.status();
	if (status == 504) return { "llm-timed-out", true, std::nullopt };
	if (status == 503 || status == 429) return { "llm-unavailable", true, std::nullopt };
	//案の形と、断片と対象の突き合わせに合わない
	if (status == 400 || e.error().starts_with("invalid_reconstruction") || e.error() == "llm_no_json" || e.error() == "llm_bad_json")
		return { "llm-bad-output", true, std::nullopt };
	if (status == 502) return { "llm-failed", true, std::nullopt };
	return { "internal-error", true, std::nullopt };
}

//詳細を返すシーン。頼まれた物か、案が触れる物を先に、残りを地図の並びで
std::vector<std::string> chosen_scenes(const lapilli::Json& graph, const ComposeRequest& request, std::size_t limit) {
	std::vector<std::string> out;
	std::set<std::string> seen;
	const auto take = [&](const std::string& id) {
		if (out.size() < limit && seen.insert(id).second) out.push_back(id);
	};
	if (request.scenes) {
		for (const std::string& id : *request.scenes) take(id);
		return out;
	}
	for (const bool touched : { true, false })
		for (const lapilli::Json& scene : graph.at("scenes"))
			if (scene.at("touchedBy").empty() != touched) take(scene.at("id").get<std::string>());
	return out;
}

std::string added(const ChainTree::Added& result) {
	if (result.change != ChainChange::ok) throw std::logic_error("the chain refused a unit");
	return result.unit;
}

}

std::optional<ComposeRequest> parse_compose_request(const portus::Json& params) {
	if (!params.is_object()) return std::nullopt;
	ComposeRequest out;
	for (const auto& [name, value] : params.members()) {
		if (name == "ctx") continue;
		if (name == "scenes") {
			if (!value.is_array() || value.items().size() > kSceneDetails) return std::nullopt;
			auto& scenes = out.scenes.emplace();
			for (const portus::Json& item : value.items()) {
				const auto id = id_of(item);
				if (!id) return std::nullopt;
				scenes.push_back(*id);
			}
			continue;
		}
		const auto id = id_of(value);
		if (!id || (name != "project" && name != "sprint")) return std::nullopt;
		(name == "project" ? out.project : out.sprint) = *id;
	}
	if (out.project.empty()) return std::nullopt;
	return out;
}

bool compose_target_exists(db::Connection& db, const ComposeRequest& request) {
	auto project = db.prepare("SELECT 1 FROM projects WHERE id=? AND deleted_at IS NULL");
	project.bind_all(request.project);
	if (!project.first([](const db::Row&) { return true; })) return false;
	if (request.sprint.empty()) return true;
	auto sprint = db.prepare("SELECT 1 FROM spec_sprints WHERE id=? AND project_id=?");
	sprint.bind_all(request.sprint, request.project);
	return sprint.first([](const db::Row&) { return true; }).has_value();
}

portus::ChainOperation compose_operation(std::uint16_t number) {
	portus::ChainOperation out;
	out.operation = number;
	out.root_name = "spec-structure";
	out.wait_ms = 1000;
	out.timeout_ms = 450'000;
	out.retain_ms = 3'600'000;
	out.durable = true;
	out.cancellable = true;
	out.required_units = 5;
	out.required_depth = 2;
	return out;
}

routes::generation::Active& composing() {
	static routes::generation::Active active;
	return active;
}

bool compose_busy(const std::string& project) {
	auto& active = composing();
	const std::lock_guard lock(active.mutex);
	return active.projects.contains(project) || active.projects.size() >= std::size_t{ http::kLlmSlots };
}

Composer::Composer(const http::AppContext& app, Advance advance, portus::Logger log) : app_(app), advance_(std::move(advance)), log_(std::move(log)) {}

Composer::~Composer() {
	std::map<portus::ChainKey, std::unique_ptr<Job>> jobs;
	{
		const std::lock_guard lock(mutex_);
		jobs.swap(jobs_);
	}
	for (const auto& [key, job] : jobs) job->cancel = true;
	for (const auto& [key, job] : jobs) job->worker.join();
}

//終わった仕事を片付ける (錠の中)
void Composer::reap() {
	std::erase_if(jobs_, [](const auto& entry) {
		if (!entry.second->done) return false;
		entry.second->worker.join();
		return true;
	});
}

void Composer::begin(const portus::ChainKey& key, ComposeRequest request) {
	const std::lock_guard lock(mutex_);
	reap();
	if (jobs_.contains(key)) return;
	auto job = std::make_unique<Job>(key, std::move(request));
	Job& running = *job;
	jobs_.emplace(key, std::move(job));
	try {
		running.worker = std::thread([this, &running] { run(running); });
	} catch (...) {
		jobs_.erase(key);
		throw;
	}
}

void Composer::stop(const portus::ChainKey& key) {
	const std::lock_guard lock(mutex_);
	if (const auto it = jobs_.find(key); it != jobs_.end()) it->second->cancel = true;
}

void Composer::run(Job& job) {
	try {
		compose(job);
	} catch (const std::exception& e) {
		log_.error("[compose] failed", portus::Json::object({ { "chain", job.key.chain }, { "err", std::string(e.what()) } }));
		advance_(job.key, [&](ChainTree& tree, std::int64_t now) {
			//始めた単位を残さない。もう終わっていれば何も変わらない
			for (const auto& unit : tree.envelope().trace)
				if (unit.status == portus::UnitStatus::running) (void)tree.fail(unit.unit, { "internal-error", true, std::nullopt }, UnitEffect::unknown, now);
		});
	}
	job.guard.reset();
	job.done = true;
}

bool Composer::step(Job& job, const std::string& unit, UnitEffect effect, const std::function<portus::Json()>& work) {
	bool running = false;
	std::string name;
	advance_(job.key, [&](ChainTree& tree, std::int64_t now) {
		const auto* row = tree.find(unit);
		if (!row || row->status != portus::UnitStatus::accepted) return;
		name = row->name;
		running = tree.start(unit, now) == ChainChange::ok;
	});
	if (!running) return false;

	const auto fail = [&](portus::ChainProblem problem, UnitEffect left) {
		advance_(job.key, [&](ChainTree& tree, std::int64_t now) { (void)tree.fail(unit, std::move(problem), left, now); });
		return false;
	};
	try {
		portus::Json result = work();
		bool finished = false;
		advance_(job.key, [&](ChainTree& tree, std::int64_t now) {
			if (tree.set_result(unit, std::move(result)) == ChainChange::too_large) {
				(void)tree.fail(unit, { "result-too-large", false, std::nullopt }, effect, now);
				return;
			}
			finished = tree.finish(unit, now, effect) == ChainChange::ok;
		});
		return finished;
	} catch (const routes::generation::LlmCancelled&) {
		advance_(job.key, [&](ChainTree& tree, std::int64_t now) { (void)tree.confirm_cancelled(unit, UnitEffect::none, now); });
		return false;
	} catch (const AppError& e) {
		return fail(problem_of(e, name), UnitEffect::none);
	} catch (const std::exception& e) {
		//値や SQL は出さない (例外の文と単位の名前だけ)
		log_.error("[compose] unit failed", portus::Json::object({ { "chain", job.key.chain }, { "unit", name }, { "err", std::string(e.what()) } }));
		//案を保存する単位は、保存できたかどうかが分からない
		return fail({ "internal-error", true, std::nullopt }, effect == UnitEffect::none ? UnitEffect::none : UnitEffect::unknown);
	}
}

void Composer::compose(Job& job) {
	const std::string& pid = job.request.project;
	const std::string& root = job.key.call;
	std::string check, fragments, structure, graph;
	bool begun = false;
	advance_(job.key, [&](ChainTree& tree, std::int64_t now) {
		if (tree.start(root, now) != ChainChange::ok) return;
		const auto add = [&](const char* name, const std::string& after) {
			portus::UnitSpec unit;
			unit.name = name;
			unit.after = after;
			return added(tree.add(root, unit, now));
		};
		check = add("spec-check", "");
		fragments = add("fragments", check);
		structure = add("structure", fragments);
		graph = add("scene-graph", structure);
		begun = true;
	});
	if (!begun) return;

	lapilli::Json material, proposal, map, scenes;
	std::vector<std::pair<std::string, std::string>> details;	//単位、シーン
	portus::Json failed = portus::Json::array();

	const bool composed =
		step(job, check, UnitEffect::none, [&] { return to_portus(spec_check(*http::open_db(app_), pid)); }) &&
		step(job, fragments, UnitEffect::none,
			[&] {
				material = load_material(*http::open_db(app_), pid, job.request.sprint);
				return to_portus(fragments_result(material));
			}) &&
		step(job, structure, UnitEffect::committed,
			[&] {
				proposal = propose(app_, pid, material, &job.cancel);
				return to_portus(structure_result(proposal));
			}) &&
		step(job, graph, UnitEffect::none, [&] {
			map = routes::load_scene_map(*http::open_db(app_), pid);
			scenes = scene_graph_result(map, proposal.at("plan"));
			std::vector<std::string> chosen;
			advance_(job.key, [&](ChainTree& tree, std::int64_t now) {
				chosen = chosen_scenes(scenes, job.request, std::min(kSceneDetails, tree.units_left()));
				for (const std::string& scene : chosen) {
					portus::UnitSpec unit;
					unit.name = "scene-detail";
					unit.key = scene;
					unit.required = false;
					//取消の後は足せない。その分は、始めなかった物として扱う
					if (const auto unit_added = tree.add(graph, unit, now); unit_added.change == ChainChange::ok) details.emplace_back(unit_added.unit, scene);
				}
			});
			lapilli::Json omitted = lapilli::Json::array();
			for (const lapilli::Json& scene : scenes.at("scenes"))
				if (std::ranges::find(chosen, scene.at("id").get<std::string>()) == chosen.end()) omitted.push_back(scene.at("id"));
			lapilli::Json result = scenes;
			result["omitted"] = std::move(omitted);
			//Anatomia を呼ぶ単位 (code-scenes) は、まだ載せていない
			result["code"] = "unconfigured";
			return to_portus(result);
		});

	std::size_t returned = 0;
	if (composed) {
		for (const auto& [unit, scene] : details) {
			const bool ok = step(job, unit, UnitEffect::none, [&] { return to_portus(scene_detail(*http::open_db(app_), pid, scene, map, proposal.at("plan"))); });
			if (ok) ++returned;
			else failed.push_back(scene);
		}
	}

	advance_(job.key, [&](ChainTree& tree, std::int64_t now) {
		if (composed) {
			const lapilli::Json& plan = proposal.at("plan");
			const auto size = [&](const char* key) { return static_cast<std::int64_t>(plan.contains(key) && plan.at(key).is_array() ? plan.at(key).size() : 0); };
			(void)tree.set_data(portus::Json::object({
				{ "proposal", proposal.at("id").get<std::string>() },
				{ "changes", size("changes") },
				{ "deferred", size("deferred") },
				{ "rejected", size("rejected") },
				{ "scenes", static_cast<std::int64_t>(returned) },
				{ "failedScenes", std::move(failed) },
				{ "code", "unconfigured" },
			}), now);
		}
		//子の失敗と取消は、木が根の終わり方に反映する
		(void)tree.finish(root, now);
	});
}

}
