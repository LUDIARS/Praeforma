// Domain: declared-frontend
//各サービスのシーン。リポ置き場の git を読み、宣言からシーンのつながりと足りない物を出す。DB は使わない
#include <algorithm>
#include <chrono>
#include <future>
#include <mutex>
#include <set>

#include "pf/areas/a13_frontend/operations.hpp"
#include "pf/areas/a13_frontend/repo_reader.hpp"
#include "pf/areas/a13_frontend/scene_report.hpp"
#include "pf/areas/a13_frontend/shapes.hpp"
#include "pf/git/activity.hpp"
#include "pf/http/app_error.hpp"

namespace pf::frontend {

namespace {

using http::AppError;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr auto kKeep = std::chrono::seconds(30);	//枝の一覧を覚えておく長さ
constexpr std::size_t kMaxRefs = 40;	//宣言を探す枝の数。新しい順
constexpr std::size_t kAtOnce = 8;

//リポ 1 つの、宣言を持つ枝。先頭が既定
struct Repo {
	std::string name;
	fs::path dir;
	std::vector<Ref> refs;
	std::shared_ptr<const Snapshot> snapshot;	//既定の枝
	std::string problem;
};

bool is_main(const std::string& ref) { return ref == "main" || ref == "master" || ref == "origin/main" || ref == "origin/master"; }

Repo look_at(std::string name, const fs::path& dir) {
	Repo repo{ .name = std::move(name), .dir = dir, .refs = {}, .snapshot = nullptr, .problem = {} };
	try {
		std::vector<Ref> refs = list_refs(dir);
		//main があればそちらを先に。無ければ、宣言を持つ一番新しい枝 (まだ取り込んでいない宣言も確かめられるように)
		std::ranges::stable_partition(refs, [](const Ref& ref) { return is_main(ref.name); });
		if (refs.size() > kMaxRefs) refs.resize(kMaxRefs);
		std::map<std::string, bool> known;
		for (Ref& ref : refs) {
			const auto [it, fresh] = known.try_emplace(ref.commit, false);
			if (fresh) it->second = has_declarations(dir, ref.commit);
			if (it->second) repo.refs.push_back(std::move(ref));
		}
		if (!repo.refs.empty()) repo.snapshot = read_snapshot(dir, repo.refs.front().commit);
	} catch (const std::exception& e) {
		repo.problem = e.what();
	}
	return repo;
}

//Thread-safety: thread-safe
class Shelf {
public:
	std::vector<std::shared_ptr<const Repo>> all(const fs::path& root) {
		const std::lock_guard lock(mutex_);
		if (root == root_ && read_ && Clock::now() - at_ < kKeep) return repos_;
		const auto dirs = git::list_repo_dirs(root);
		std::vector<std::pair<std::string, fs::path>> todo;
		for (const auto& [key, dir] : dirs) todo.emplace_back(dir.filename().string(), dir);
		std::vector<std::shared_ptr<const Repo>> found(todo.size());
		std::vector<std::future<void>> hands;
		std::atomic<std::size_t> next = 0;
		for (std::size_t i = 0; i < std::min(kAtOnce, todo.size()); ++i) {
			hands.push_back(std::async(std::launch::async, [&] {
				for (std::size_t at = next++; at < todo.size(); at = next++) found[at] = std::make_shared<const Repo>(look_at(todo[at].first, todo[at].second));
			}));
		}
		for (auto& hand : hands) hand.get();
		std::erase_if(found, [](const auto& repo) { return repo->refs.empty() && repo->problem.empty(); });
		repos_ = std::move(found);
		root_ = root;
		at_ = Clock::now();
		read_ = true;
		return repos_;
	}

private:
	std::mutex mutex_;
	fs::path root_;
	Clock::time_point at_;
	bool read_ = false;
	std::vector<std::shared_ptr<const Repo>> repos_;
};

std::vector<std::shared_ptr<const Repo>> repos(Call& call) {
	static Shelf shelf;
	//リポの中身を見せるのは、手元で動く個人用モードだけ (git_activity と同じ)
	if (!call.app.config.local_mode || !call.app.repo_root) throw AppError::forbidden("scenes_are_local_only");
	return shelf.all(git::default_repos_root(process_env, *call.app.repo_root));
}

//選ばれたサービス 1 つ
struct Chosen {
	std::shared_ptr<const Repo> repo;
	Ref ref;
	std::shared_ptr<const Snapshot> snapshot;
	const Declared* set = nullptr;
};

Chosen choose(Call& call) {
	const std::string repo_name = call.text("repo"), ref_name = call.text("ref"), app_name = call.text("app");
	const auto all = repos(call);
	const auto repo = std::ranges::find_if(all, [&](const auto& one) { return one->name == repo_name && !one->refs.empty(); });
	if (repo == all.end()) throw AppError::not_found("service_not_found");
	const auto ref = ref_name.empty() ? (*repo)->refs.begin() : std::ranges::find((*repo)->refs, ref_name, &Ref::name);
	if (ref == (*repo)->refs.end()) throw AppError::not_found("ref_not_found");
	Chosen out{ .repo = *repo, .ref = *ref, .snapshot = ref->commit == (*repo)->refs.front().commit ? (*repo)->snapshot : read_snapshot((*repo)->dir, ref->commit) };
	if (!out.snapshot) throw AppError::not_found("service_not_found");
	const auto set = std::ranges::find_if(out.snapshot->declared, [&](const Declared& one) { return app_name.empty() || one.name() == app_name; });
	if (set == out.snapshot->declared.end()) throw AppError::not_found("app_not_found");
	out.set = &*set;
	return out;
}

//直す所の並び。1 件を見分けられるように、文字のままではなく欄を持たせる
Json whats(const std::vector<std::string>& lines) {
	Json out = Json::array();
	for (const std::string& line : lines) out.push_back(Json{ { "what", line } });
	return out;
}

std::string words_of(const Json& one, const char* name) {
	const auto it = one.find(name);
	return it == one.end() || !it->is_string() ? std::string() : it->get<std::string>();
}

//1 つの commit の調べた結果。宣言が同じなら同じなので、commit とまとめで覚える
struct Reading {
	std::shared_ptr<const Snapshot> snapshot;	//下の SpecLink が指す
	std::map<std::string, SceneReport> scenes;
	std::map<std::string, std::vector<SpecLink>> specs;
};
std::shared_ptr<const Reading> reading_of(const std::shared_ptr<const Snapshot>& snapshot, const Declared& set) {
	static std::mutex mutex;
	static std::map<const Declared*, std::shared_ptr<const Reading>> kept;
	const std::lock_guard lock(mutex);
	if (const auto it = kept.find(&set); it != kept.end()) return it->second;
	auto made = std::make_shared<Reading>();
	made->snapshot = snapshot;
	for (const auto& [name, scene] : set.scenes) {
		SceneReport report = inspect_scene(set, name);
		made->specs[name] = specs_of(*snapshot, report);
		made->scenes.emplace(name, std::move(report));
	}
	if (kept.size() > 64) kept.clear();
	kept[&set] = made;
	return made;
}

Json service_row(const Repo& repo, const Ref& ref, const std::shared_ptr<const Snapshot>& snapshot, const Declared& set) {
	const auto reading = reading_of(snapshot, set);
	std::size_t broken = set.problems.size(), linked = 0;
	for (const auto& [name, scene] : reading->scenes) {
		if (!scene.problems.empty() || !scene.missing.empty()) ++broken;
		if (!reading->specs.at(name).empty()) ++linked;
	}
	const auto planned = std::ranges::count_if(set.operations, [](const auto& one) { return one.second.planned; });
	const std::string title = words_of(set.app, "title");
	Json refs = Json::array();
	for (const Ref& one : repo.refs) refs.push_back(one.name);
	return Json{ { "repo", repo.name }, { "app", set.name() }, { "title", title.empty() ? set.name() : title }, { "service", set.service() }, { "contract", words_of(set.app, "contract") },
		{ "ref", ref.name }, { "commit", ref.commit }, { "short", ref.commit.substr(0, 8) }, { "committed_at", ref.committed_at }, { "subject", ref.subject }, { "on_main", is_main(ref.name) },
		{ "path", set.app_path }, { "scenes", set.scenes.size() }, { "parts", set.parts.size() }, { "operations", set.operations.size() }, { "planned", planned },
		{ "broken", broken }, { "linked", linked }, { "specs", snapshot->specs.size() }, { "has_operations", set.has_operations }, { "problems", whats(set.problems) }, { "refs", std::move(refs) } };
}

Json services(Call& call) {
	Json rows = Json::array(), unread = Json::array();
	for (const auto& repo : repos(call)) {
		if (!repo->problem.empty()) {
			unread.push_back(Json{ { "repo", repo->name }, { "why", repo->problem } });
			continue;
		}
		for (const Declared& set : repo->snapshot->declared) rows.push_back(service_row(*repo, repo->refs.front(), repo->snapshot, set));
	}
	return Json{ { "services", std::move(rows) }, { "unread", std::move(unread) } };
}

Json list_scenes(Call& call) {
	const Chosen chosen = choose(call);
	const auto reading = reading_of(chosen.snapshot, *chosen.set);
	const Json menu = chosen.set->app.value("scenes", Json::array());
	std::vector<std::string> order;
	for (const Json& name : menu) if (name.is_string() && chosen.set->scenes.contains(name.get<std::string>())) order.push_back(name.get<std::string>());
	const std::set<std::string> shown(order.begin(), order.end());
	for (const auto& [name, scene] : chosen.set->scenes) if (!shown.contains(name)) order.push_back(name);

	Json rows = Json::array(), counts{ { "all", order.size() }, { "ok", 0 }, { "broken", 0 }, { "waiting", 0 }, { "unlinked", 0 } };
	const auto add = [&](const char* name) { counts[name] = counts[name].get<int>() + 1; };
	for (const std::string& name : order) {
		const SceneReport& scene = reading->scenes.at(name);
		const auto& specs = reading->specs.at(name);
		const std::string works = scene.works(*chosen.set);
		const bool broken = !scene.problems.empty() || !scene.missing.empty(), waiting = works == "some" || works == "none";
		add(broken ? "broken" : waiting ? "waiting" : "ok");
		if (specs.empty()) add("unlinked");
		rows.push_back(Json{ { "name", name }, { "title", scene.title }, { "menu", shown.contains(name) }, { "parts", scene.parts.size() }, { "reads", scene.reads.size() }, { "acts", scene.acts.size() },
			{ "specs", specs.size() }, { "problems", scene.problems.size() + scene.missing.size() }, { "works", works }, { "mark", broken ? "broken" : waiting ? "waiting" : "ok" } });
	}
	return Json{ { "service", service_row(*chosen.repo, chosen.ref, chosen.snapshot, *chosen.set) }, { "counts", std::move(counts) }, { "scenes", std::move(rows) } };
}

Json use_row(const Declared& set, const OperationUse& use) {
	const auto it = set.operations.find(use.op);
	const Operation* known = it == set.operations.end() ? nullptr : &it->second;
	Json given = Json::array(), fields = Json::array();
	std::set<std::string> names;
	const auto type = [&](const std::string& name) -> std::string {
		if (!known || !known->input.contains("properties") || !known->input["properties"].contains(name)) return "";
		return type_words(known->input["properties"][name]);
	};
	for (const auto& [name, from] : use.given) {
		names.insert(name);
		given.push_back(Json{ { "name", name }, { "type", type(name) }, { "from", from } });
	}
	if (known && known->input.contains("properties")) {
		for (const auto& [name, shape] : known->input["properties"].items()) if (!names.contains(name)) given.push_back(Json{ { "name", name }, { "type", type(name) }, { "from", Json::array() } });
	}
	for (const std::string& path : use.fields) {
		const Json* shape = known && known->output ? shape_at(*known->output, path) : nullptr;
		fields.push_back(Json{ { "path", path }, { "type", shape ? type_words(*shape) : "" } });
	}
	return Json{ { "op", use.op }, { "about", known ? known->about : "" }, { "level", known ? known->level : "unknown" }, { "planned", known && known->planned }, { "why", known ? known->why : "" },
		{ "route", known ? known->route : "" }, { "has_output", known && known->output.has_value() }, { "confirms", use.confirms }, { "parts", use.parts }, { "given", std::move(given) }, { "fields", std::move(fields) } };
}

Json show_scene(Call& call) {
	const Chosen chosen = choose(call);
	const Declared& set = *chosen.set;
	const std::string name = call.text("scene");
	const auto reading = reading_of(chosen.snapshot, set);
	const auto found = reading->scenes.find(name);
	if (found == reading->scenes.end()) throw AppError::not_found("scene_not_found");
	const SceneReport& scene = found->second;
	const Json& declared = set.scenes.at(name);
	const Json menu = set.app.value("scenes", Json::array());
	const auto file = [&](const std::string& key) {
		const auto it = set.files.find(key);
		return it == set.files.end() ? std::string() : it->second;
	};

	std::map<std::string, std::string> needed;
	for (const Json& need : declared.value("needs", Json::array())) needed[words_of(need, "part")] = words_of(need, "why");
	std::vector<Json> parts;
	Json links = Json::array(), specs = Json::array(), reads = Json::array(), acts = Json::array(), from = Json::array();
	for (const auto& [part, called] : scene.parts) {
		const auto need = needed.find(called);
		parts.push_back(Json{ { "name", part }, { "title", words_of(set.parts.at(part), "title") }, { "required", need != needed.end() }, { "why", need == needed.end() ? "" : need->second },
			{ "replaces", called == part ? "" : called }, { "path", file("part " + part) } });
	}
	std::ranges::stable_partition(parts, [](const Json& part) { return part["required"].get<bool>(); });
	for (const OperationUse& use : scene.reads) reads.push_back(use_row(set, use));
	for (const OperationUse& use : scene.acts) acts.push_back(use_row(set, use));
	for (const SceneLink& link : scene.links) {
		const auto target = reading->scenes.find(link.to);
		links.push_back(Json{ { "to", link.to }, { "title", link.scene && target != reading->scenes.end() ? target->second.title : link.to }, { "scene", link.scene }, { "exists", link.exists } });
	}
	for (const auto& [other, report] : reading->scenes) {
		if (other != name && std::ranges::any_of(report.links, [&](const SceneLink& link) { return link.scene && link.to == name; })) from.push_back(Json{ { "name", other }, { "title", report.title } });
	}
	for (const SpecLink& link : reading->specs.at(name)) {
		specs.push_back(Json{ { "id", link.spec->id }, { "title", link.spec->title }, { "path", link.spec->path }, { "status", link.spec->status }, { "summary", link.spec->summary }, { "how", link.how }, { "terms", link.terms } });
	}
	return Json{ { "service", service_row(*chosen.repo, chosen.ref, chosen.snapshot, set) },
		{ "scene", { { "name", name }, { "title", scene.title }, { "about", words_of(declared, "about") }, { "own", declared.value("own", false) }, { "menu", std::ranges::find(menu, Json(name)) != menu.end() }, { "path", file("scene " + name) }, { "works", scene.works(set) } } },
		{ "parts", Json(parts) }, { "missing", scene.missing }, { "reads", std::move(reads) }, { "acts", std::move(acts) }, { "links", std::move(links) }, { "from", std::move(from) },
		{ "specs", std::move(specs) }, { "problems", whats(scene.problems) }, { "draw", drawing_of(set, scene) } };
}

}

std::vector<ScreenOperation> scene_operations() {
	const Json lines = Json::array({ "text" });
	const Json what = { { "what", "text" } };
	const Json service = { { "repo", "text" }, { "app", "text" }, { "title", "text" }, { "service", "text" }, { "contract", "text" }, { "ref", "text" }, { "commit", "text" }, { "short", "text" },
		{ "committed_at", "iso" }, { "subject", "text" }, { "on_main", "flag" }, { "path", "text" }, { "scenes", "integer" }, { "parts", "integer" }, { "operations", "integer" }, { "planned", "integer" },
		{ "broken", "integer" }, { "linked", "integer" }, { "specs", "integer" }, { "has_operations", "flag" }, { "problems", Json::array({ what }) }, { "refs", lines } };
	const Json use = { { "op", "text" }, { "about", "text" }, { "level", "=read|write|human|unknown" }, { "planned", "flag" }, { "why", "text" }, { "route", "text" }, { "has_output", "flag" }, { "confirms", "flag" },
		{ "parts", lines }, { "given", Json::array({ { { "name", "text" }, { "type", "text" }, { "from", lines } } }) }, { "fields", Json::array({ { { "path", "text" }, { "type", "text" } } }) } };
	const Json which = { { "repo", "text:120" }, { "app?", "text:80" }, { "ref?", "text:200" } };
	Json one = which;
	one["scene"] = "text:80";
	const auto op = [](std::string name, std::string about, Json input, Json output, std::function<Json(Call&)> run) {
		return ScreenOperation{ .name = std::move(name), .level = Level::read, .about = std::move(about), .input = std::move(input), .output = std::move(output), .run = std::move(run), .input_schema = {}, .output_schema = {} };
	};
	return {
		op("scenes.services", "画面を MONAD の宣言で持つサービス。リポの git から読むので、commit が付く", Json::object(),
			{ { "services", Json::array({ service }) }, { "unread", Json::array({ { { "repo", "text" }, { "why", "text" } } }) } }, services),
		op("scenes.list", "サービスのシーン。mark は ok、waiting (口がまだ無い操作を使う)、broken (欠けか食い違いがある)。ref を省くと main、無ければ宣言を持つ一番新しい枝", which,
			{ { "service", service }, { "counts", { { "all", "integer" }, { "ok", "integer" }, { "waiting", "integer" }, { "broken", "integer" }, { "unlinked", "integer" } } },
				{ "scenes", Json::array({ { { "name", "text" }, { "title", "text" }, { "menu", "flag" }, { "parts", "integer" }, { "reads", "integer" }, { "acts", "integer" }, { "specs", "integer" },
					{ "problems", "integer" }, { "works", "=all|some|none|still" }, { "mark", "=ok|waiting|broken" } } }) } }, list_scenes),
		op("scenes.show", "シーン 1 つの、パーツ、操作の IN と OUT、行き先、仕様、足りない物。draw は描くのに要る宣言と操作の形", one,
			{ { "service", service }, { "scene", { { "name", "text" }, { "title", "text" }, { "about", "text" }, { "own", "flag" }, { "menu", "flag" }, { "path", "text" }, { "works", "=all|some|none|still" } } },
				{ "parts", Json::array({ { { "name", "text" }, { "title", "text" }, { "required", "flag" }, { "why", "text" }, { "replaces", "text" }, { "path", "text" } } }) },
				{ "missing", Json::array({ { { "part", "text" }, { "why", "text" } } }) }, { "reads", Json::array({ use }) }, { "acts", Json::array({ use }) },
				{ "links", Json::array({ { { "to", "text" }, { "title", "text" }, { "scene", "flag" }, { "exists", "flag" } } }) }, { "from", Json::array({ { { "name", "text" }, { "title", "text" } } }) },
				{ "specs", Json::array({ { { "id", "text" }, { "title", "text" }, { "path", "text" }, { "status", "text" }, { "summary", "text" }, { "how", "=named|mentioned" }, { "terms", lines } } }) },
				{ "problems", Json::array({ what }) }, { "draw", "any" } }, show_scene),
	};
}

}
