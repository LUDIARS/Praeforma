// Domain: concept-sheet
//企画概要書: Node 版の実装で作った期待値 (fixtures/03-concept-sheets.json) との一致と、
//生成の枠・自動更新の予約 (server/src/lib/__tests__/concept-sheet-auto-update.test.ts と同じ筋)、Codex の起動
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include "check.hpp"
#include "lapilli/fs.hpp"
#include "lapilli/json.hpp"
#include "pf/areas/a03_concept_sheets/astra.hpp"
#include "pf/areas/a03_concept_sheets/auto_update.hpp"
#include "pf/areas/a03_concept_sheets/candidates.hpp"
#include "pf/areas/a03_concept_sheets/jobs.hpp"
#include "pf/areas/a03_concept_sheets/sheet_html.hpp"
#include "pf/areas/a03_concept_sheets/writer.hpp"
#include "pf/http/app_error.hpp"

using namespace pf::concept_sheets;
using namespace std::chrono_literals;
using lapilli::Json;
using pf::http::AppError;

namespace {

const Json& fixture() {
	static const Json data = [] {
		std::ifstream in(std::string(PF_TEST_FIXTURES) + "/03-concept-sheets.json", std::ios::binary);
		std::ostringstream text;
		text << in.rdbuf();
		return lapilli::json::parse(text.str());
	}();
	return data;
}
std::string str(const Json& v, const char* key) { return v.at(key).get<std::string>(); }

constexpr std::int64_t kNow = 1790380800000;	//2026-09-26T00:00:00Z
constexpr const char* kNowIso = "2026-09-26T00:00:00.000Z";

int busy_status(Jobs& jobs, const std::string& pid) {
	try {
		jobs.release(jobs.start(pid, "s", "manual"));
		return 0;
	} catch (const AppError& e) {
		return e.error() == "concept_sheet_generation_busy" ? e.status() : -1;
	}
}

//時計を進めずに「静かな時間が過ぎた」ことにする
struct FakeTimers {
	std::map<int, std::pair<std::function<void()>, std::chrono::milliseconds>> pending;
	int next = 0;
	std::function<void()> set(std::chrono::milliseconds ms, std::function<void()> fn) {
		const int id = ++next;
		pending[id] = { std::move(fn), ms };
		return [this, id] { pending.erase(id); };
	}
	void elapse() {
		auto due = std::move(pending);
		pending.clear();
		for (auto& [id, timer] : due) timer.first();
	}
};

struct Harness {
	FakeTimers timers;
	Jobs jobs{ [] { return kNow; } };
	std::vector<std::string> warnings;
	std::function<std::vector<std::string>()> targets = [] { return std::vector<std::string>(); };
	std::function<void(const std::string&, const std::string&)> regenerate = [](const std::string&, const std::string&) {};
	std::vector<std::string> outdated;
	std::shared_ptr<AutoUpdater> updater;
	Harness() {
		AutoUpdaterDeps deps;
		deps.jobs = &jobs;
		deps.find_targets = [this](const std::string&) { return targets(); };
		deps.find_outdated_projects = [this] { return outdated; };
		deps.regenerate = [this](const std::string& pid, const std::string& id) { regenerate(pid, id); };
		deps.set_timer = [this](std::chrono::milliseconds ms, std::function<void()> fn) { return timers.set(ms, std::move(fn)); };
		deps.now_ms = [] { return kNow; };
		deps.warn = [this](const std::string& message) { warnings.push_back(message); };
		updater = AutoUpdater::create(std::move(deps));
	}
};

}

TEST_CASE("紙面の HTML の検査は Node 版と同じ") {
	for (const Json& c : fixture().at("html")) {
		Json issues = Json::array();
		for (const auto& issue : design_html_issues(str(c, "html"), 2)) issues.push_back(issue);
		if (issues != c.at("issues")) std::fprintf(stderr, "html: %s\n", c.at("html").dump().c_str());
		CHECK_EQ(issues.dump(), c.at("issues").dump());
	}
	//大きさは UTF-8 のバイト数で、300,000 までよい
	const std::string head = "<html>", tail = "</html>";
	const std::string fits = head + std::string(300'000 - head.size() - tail.size(), 'a') + tail;
	CHECK(design_html_issues(fits, 0).empty());
	CHECK_EQ(design_html_issues(fits + " ", 0).size(), std::size_t{1});
}

TEST_CASE("文言が紙面に載っているかの確認は Node 版と同じ") {
	for (const Json& c : fixture().at("shows")) {
		const bool shown = sheet_shows_text(str(c, "html"), str(c, "text"));
		if (shown != c.at("shown").get<bool>()) std::fprintf(stderr, "case: %s\n", c.dump().c_str());
		CHECK_EQ(shown, c.at("shown").get<bool>());
	}
}

TEST_CASE("悪い入力でも時間が入力の長さに比例する") {
	const auto repeat = [](const std::string& s, int n) { std::string out; for (int i = 0; i < n; ++i) out += s; return out; };
	const auto begin = std::chrono::steady_clock::now();
	for (const char* unit : { "<style ", "<", " on", " ona", "src= ", "url( ", "{{IMAGE_1", "<style></style", "&nbsp" }) {
		const std::string html = repeat(unit, 60'000);
		design_html_issues(html, 1);
		CHECK(!sheet_shows_text(html, "庭"));
	}
	CHECK(std::chrono::steady_clock::now() - begin < 20s);
}

TEST_CASE("Astra の出力の確認は Node 版と同じ") {
	for (const Json& c : fixture().at("checks")) {
		const auto labels = c.at("imageLabels").get<std::vector<std::string>>();
		const DesignCheck checked = check_output(str(c, "text"), labels, str(c, "catchcopy"));
		Json result = Json::object();
		if (checked.kind == DesignCheck::Kind::ok) {
			result["kind"] = "ok";
			result["design"] = checked.design;
		} else if (checked.kind == DesignCheck::Kind::insufficient) {
			result["kind"] = "insufficient";
		} else {
			result["kind"] = "issues";
			result["issues"] = checked.repair.issues;
			result["html"] = checked.repair.html;
		}
		CHECK_EQ(result.dump(), c.at("result").dump());
	}
}

TEST_CASE("依頼文と出力の形は Node 版と同じ") {
	for (const Json& c : fixture().at("prompts")) {
		const Json& input = c.at("input");
		const Json& m = input.at("material");
		Material material;
		material.project_name = str(m, "projectName");
		material.catchcopy = str(m.at("catchcopy"), "text");
		material.ux = m.at("ux");
		material.planning_constraints = m.at("planningConstraints");
		material.cores = m.at("cores");
		material.specs = m.at("specs");
		std::vector<SceneCandidate> scenes;
		for (const Json& s : input.at("scenes")) {
			SceneCandidate scene;
			scene.image.label = str(s, "label");
			scene.ref = Json{ { "kind", s.at("kind") }, { "note", s.at("note") } };
			scene.featured = s.at("featured").get<bool>();
			scenes.push_back(std::move(scene));
		}
		std::optional<Repair> repair;
		if (const Json& r = input.at("repair"); !r.is_null()) repair = Repair{ r.at("issues").get<std::vector<std::string>>(), str(r, "html") };
		CHECK_EQ(build_prompt({ str(input, "skill"), material, scenes, str(input, "instructions"), input.at("previous"), input.at("mode") == "auto", repair }), str(c, "prompt"));
	}
	CHECK_EQ(lapilli::json::stringify(output_schema()), str(fixture(), "outputSchema"));
}

TEST_CASE("候補の既定・画像の確認・画像の digest は Node 版と同じ") {
	for (const Json& c : fixture().at("candidates"))
		CHECK_EQ(Json(default_candidate_ids(c.at("visuals").get<std::vector<Json>>())).dump(), c.at("ids").dump());
	for (const Json& c : fixture().at("images")) {
		Json result = Json::object();
		try {
			const SceneImage image = decode_scene_image("a", str(c, "dataUrl"));
			result = Json{ { "mimeType", image.mime_type }, { "digest", image.digest }, { "size", image.bytes.size() } };
		} catch (const AppError& e) {
			result = Json{ { "error", e.error() }, { "status", e.status() } };
		}
		CHECK_EQ(result.dump(), c.at("result").dump());
	}
	CHECK_EQ(images_digest({ { "庭の\"画面\"", "d1" }, { "b", "d2" } }), str(fixture(), "imagesDigest"));
	//4 MiB ちょうどは通り、1 バイト超えると 413
	const auto png = [](std::size_t size) {
		static constexpr char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string bytes = "\x89PNG";
		bytes.resize(size);
		std::string out = "data:image/png;base64,";
		for (std::size_t i = 0; i < size; i += 3) {
			unsigned v = 0;
			for (std::size_t k = 0; k < 3; ++k) v = (v << 8) | (i + k < size ? static_cast<unsigned char>(bytes[i + k]) : 0u);
			for (std::size_t k = 0; k < 4; ++k) out += i + k > size ? '=' : table[(v >> (18 - 6 * k)) & 63];
		}
		return out;
	};
	CHECK_EQ(decode_scene_image("a", png(kSceneImageMaxBytes)).bytes.size(), kSceneImageMaxBytes);
	try {
		decode_scene_image("a", png(kSceneImageMaxBytes + 1));
		CHECK(false);
	} catch (const AppError& e) {
		CHECK_EQ(e.status(), 413);
	}
}

TEST_CASE("生成の枠: 同じ project は 1 本、全体で 2 本、失敗だけを残す") {
	Jobs jobs([] { return kNow; });
	const auto a = jobs.start("a", "s1", "manual");
	CHECK_EQ(jobs.get("a").dump(), std::string(R"({"sheetId":"s1","trigger":"manual","state":"running","startedAt":")") + kNowIso + "\"}");
	CHECK_EQ(busy_status(jobs, "a"), 429);
	const auto b = jobs.start("b", "s2", "auto");
	CHECK_EQ(busy_status(jobs, "c"), 429);
	jobs.run(a, [] {});
	CHECK(jobs.get("a").is_null());
	jobs.run(b, [] { throw AppError("astra_timeout", 504); });
	CHECK_EQ(jobs.get("b").dump(), std::string(R"({"sheetId":"s2","trigger":"auto","state":"failed","startedAt":")") + kNowIso + R"(","finishedAt":")" + kNowIso + R"(","error":"astra_timeout"})");
	jobs.run(jobs.start("b", "s3", "manual"), [] { throw std::runtime_error("boom"); });
	CHECK_EQ(str(jobs.get("b"), "error"), std::string("concept_sheet_generation_failed"));
	jobs.run(jobs.start("b", "s4", "manual"), [] { throw Cancelled(); });
	CHECK(jobs.get("b").is_null());
}

TEST_CASE("自動更新: 最後の変更から 10 分待ち、古いシートを 1 枚ずつ作り直す") {
	Harness h;
	std::vector<std::string> targets = { "s1", "s2" }, regenerated;
	h.targets = [&] { return targets; };
	h.regenerate = [&](const std::string& pid, const std::string& id) {
		regenerated.push_back(pid + ":" + id);
		std::erase(targets, id);
	};
	h.updater->notify_change("p");
	h.updater->notify_change("p");
	CHECK_EQ(h.timers.pending.size(), std::size_t{1});
	CHECK(h.timers.pending.begin()->second.second == 10min);
	CHECK_EQ(h.updater->scheduled_at("p").value_or("-"), std::string("2026-09-26T00:10:00.000Z"));
	CHECK(!h.updater->scheduled_at("other"));
	CHECK(regenerated.empty());
	h.timers.elapse();
	CHECK_EQ(regenerated.size(), std::size_t{2});
	CHECK(regenerated == std::vector<std::string>({ "p:s1", "p:s2" }));
	CHECK(!h.updater->scheduled_at("p"));
	CHECK(h.jobs.get("p").is_null());
}

TEST_CASE("自動更新: 枠が埋まっていれば待ち直し、走っている間の変更は次の予約に任せる") {
	Harness h;
	std::vector<std::string> regenerated;
	h.targets = [&] { return std::vector<std::string>{ "s1" }; };
	h.regenerate = [&](const std::string&, const std::string& id) {
		regenerated.push_back(id);
		CHECK_EQ(str(h.jobs.get("p"), "trigger"), std::string("auto"));
		CHECK_EQ(busy_status(h.jobs, "p"), 429);
		h.updater->notify_change("p");
	};
	const auto manual = h.jobs.start("p", "s1", "manual");
	h.updater->notify_change("p");
	h.timers.elapse();
	CHECK(regenerated.empty());
	CHECK_EQ(h.timers.pending.size(), std::size_t{1});
	h.jobs.run(manual, [] {});
	h.timers.elapse();
	CHECK_EQ(regenerated.size(), std::size_t{1});
	CHECK_EQ(h.timers.pending.size(), std::size_t{1});
}

TEST_CASE("自動更新: 失敗したものは次の変更まで作り直さない。起動時に予約し直す") {
	Harness h;
	int calls = 0;
	h.targets = [] { return std::vector<std::string>{ "s1" }; };
	h.outdated = { "p" };
	h.regenerate = [&](const std::string&, const std::string&) {
		++calls;
		throw AppError("astra_failed", 502);
	};
	h.updater->notify_change("p");
	h.timers.elapse();
	CHECK_EQ(calls, 1);
	CHECK_EQ(str(h.jobs.get("p"), "error"), std::string("astra_failed"));
	h.updater->reschedule_outdated();
	CHECK_EQ(h.updater->scheduled_at("p").value_or("-"), std::string("2026-09-26T00:10:00.000Z"));
	h.timers.elapse();
	CHECK_EQ(calls, 1);
	h.updater->notify_change("p");
	h.timers.elapse();
	CHECK_EQ(calls, 2);
}

TEST_CASE("自動更新: 止めたら予約を解除し、以後は予約しない") {
	Harness h;
	h.targets = []() -> std::vector<std::string> { throw std::runtime_error("lookup failed"); };
	h.updater->notify_change("p");
	h.updater->notify_change("q");
	h.timers.elapse();
	CHECK_EQ(h.warnings.size(), std::size_t{2});
	h.updater->notify_change("p");
	h.updater->stop();
	CHECK(h.timers.pending.empty());
	CHECK(!h.updater->scheduled_at("p"));
	h.updater->notify_change("p");
	CHECK(h.timers.pending.empty());
}

TEST_CASE("自動更新: 取り消しと行き違いで動き出した古い予約は無視する") {
	Harness h;
	int calls = 0;
	h.targets = [&] { return calls ? std::vector<std::string>() : std::vector<std::string>{ "s1" }; };
	h.regenerate = [&](const std::string&, const std::string&) { ++calls; };
	h.updater->notify_change("p");
	const auto late = h.timers.pending.begin()->second.first;
	h.updater->notify_change("p");
	late();
	CHECK_EQ(calls, 0);
	CHECK(h.updater->scheduled_at("p").has_value());
	h.timers.elapse();
	CHECK_EQ(calls, 1);
}

TEST_CASE("Codex の実行ファイルの決め方") {
	const auto env = [](std::map<std::string, std::string> values) {
		return [values](const std::string& name) { const auto it = values.find(name); return it == values.end() ? std::nullopt : std::optional(it->second); };
	};
	CHECK_EQ(resolve_codex_bin(env({})), std::string("codex"));
	CHECK_EQ(resolve_codex_bin(env({ { "PRAEFORMA_CODEX_BIN", "/x/codex" } })), std::string("/x/codex"));
	CHECK_EQ(resolve_codex_bin(env({ { "PRAEFORMA_CODEX_BIN", "" }, { "LOCALAPPDATA", "/no/such/dir" } })), std::string("codex"));
	const auto base = std::filesystem::temp_directory_path() / ("pf-codex-" + std::to_string(std::hash<std::thread::id>()(std::this_thread::get_id())));
	const auto exe = base / "Programs" / "OpenAI" / "Codex" / "bin" / "codex.exe";
	lapilli::fs::write_file(exe, "x");
	CHECK_EQ(resolve_codex_bin(env({ { "LOCALAPPDATA", lapilli::fs::to_utf8(base) } })), lapilli::fs::to_utf8(exe));
	std::filesystem::remove_all(base);
}

#ifndef _WIN32
namespace {
//TMPDIR を専用の場所にし、偽の codex (sh) を置く。片付いたかを見られるように、一時フォルダの残りを数える
struct CodexSandbox {
	std::filesystem::path root;
	std::string bin;
	explicit CodexSandbox(const std::string& script) {
		std::string name = "/tmp/pf-astra-test-XXXXXX";
		root = mkdtemp(name.data());
		std::filesystem::create_directory(root / "tmp");
		bin = (root / "codex").string();
		lapilli::fs::write_file(bin, "#!/bin/sh\n" + script);
		std::filesystem::permissions(bin, std::filesystem::perms::owner_all);
		setenv("TMPDIR", (root / "tmp").c_str(), 1);
		setenv("LUDIARS_ONESHOT_MODEL_ASTRA", "gpt-test-astra", 1);
	}
	~CodexSandbox() {
		unsetenv("TMPDIR");
		unsetenv("LUDIARS_ONESHOT_MODEL_ASTRA");
		std::filesystem::remove_all(root);
	}
	bool clean() const { return std::filesystem::is_empty(root / "tmp"); }
	//結果の文か、AppError の code と status、打ち切り
	std::string run(std::chrono::milliseconds timeout = 20s, const std::atomic<bool>* cancel = nullptr) const {
		const std::string prompt(200'000, 'p');
		std::vector<SceneCandidate> images(1);
		images[0].image = { "a", "image/jpeg", "d", "bytes" };
		const Json schema = Json::object();
		try {
			const AstraResponse r = run_astra(bin, { prompt, images, schema, "high", timeout }, cancel);
			return r.model + " " + r.text;
		} catch (const AppError& e) {
			return e.error() + " " + std::to_string(e.status());
		} catch (const Cancelled&) {
			return "cancelled";
		}
	}
};
//引数の -o の次へ書く
constexpr const char* kFindOut = "while [ $# -gt 0 ]; do [ \"$1\" = -o ] && out=$2; shift; done\n";
}

TEST_CASE("Codex の起動: 成功・失敗・時間切れ・打ち切りのどれでも一時フォルダを消す") {
	{
		//進行ログが多くても止まらず、結果のファイルだけを読む
		CodexSandbox s(std::string(kFindOut) + "n=$(wc -c)\nhead -c 3000000 /dev/zero; head -c 3000000 /dev/zero >&2\nprintf '%s %s' $n \"$(cat \"$(dirname \"$out\")/scene-0.jpg\")\" > \"$out\"\n");
		CHECK_EQ(s.run(), std::string("gpt-test-astra 200000 bytes"));
		CHECK(s.clean());
	}
	{
		CodexSandbox s("cat >/dev/null; exit 3\n");
		CHECK_EQ(s.run(), std::string("astra_failed 502"));
		CHECK(s.clean());
	}
	{
		CodexSandbox s(std::string(kFindOut) + "cat >/dev/null; printf ' \\n' > \"$out\"\n");
		CHECK_EQ(s.run(), std::string("astra_no_output 502"));
		CHECK(s.clean());
	}
	{
		CodexSandbox s("cat >/dev/null; sleep 30\n");
		const auto begin = std::chrono::steady_clock::now();
		CHECK_EQ(s.run(300ms), std::string("astra_timeout 504"));
		std::atomic<bool> cancel{ false };
		std::thread stopper([&] { std::this_thread::sleep_for(200ms); cancel = true; });
		CHECK_EQ(s.run(20s, &cancel), std::string("cancelled"));
		stopper.join();
		CHECK(std::chrono::steady_clock::now() - begin < 10s);
		CHECK(s.clean());
	}
	{
		CodexSandbox s("");
		std::filesystem::remove(s.bin);
		CHECK_EQ(s.run(), std::string("astra_unavailable 503"));
		CHECK(s.clean());
	}
}
#endif

PF_TEST_MAIN()
