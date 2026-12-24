// Domain: concept-sheet
//担当03: 企画概要書 (server/src/routes/concept-sheets.ts、lib/concept-sheet-*.ts、lib/astra-cli.ts)
#include "pf/areas/areas.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>

#include "lapilli/js_math.hpp"
#include "pf/areas/a03_concept_sheets/astra.hpp"
#include "pf/areas/a03_concept_sheets/auto_update.hpp"
#include "pf/areas/a03_concept_sheets/generation.hpp"
#include "pf/areas/a03_concept_sheets/jobs.hpp"
#include "pf/areas/a03_concept_sheets/js_value.hpp"
#include "pf/areas/a03_concept_sheets/store.hpp"
#include "pf/events/material.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::areas {

namespace {

using namespace pf::http;
using namespace pf::concept_sheets;
using db::Connection;
using lapilli::Json;
using portus::Reply;
using portus::RequestContext;

//ルートと背景処理が共有する。Runtime は main が停止まで持つ
struct State {
	Runtime* runtime = nullptr;
	Jobs jobs;
	std::shared_ptr<AutoUpdater> updater;
	std::atomic<bool> cancelled{ false };	//停止で子プロセスを打ち切る
};
using StatePtr = std::shared_ptr<State>;

StatePtr& current_state() {
	static StatePtr state;
	return state;
}

const std::vector<std::string>& edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer" };
	return roles;
}

//requireRole(VIEW) と、削除されていない project かの確認。役割を返す
std::string enter_project(Connection& db, const std::string& pid) {
	const std::string role = require_role(db, pid, all_roles());
	routes::require_live_project(db, pid);
	return role;
}

///^[0-9a-f]{8}\b-[0-9a-f]{4}\b-…-[0-9a-f]{12}$/i (zod の uuid())
bool is_uuid(const std::string& s) {
	if (s.size() != 36) return false;
	for (std::size_t i = 0; i < s.size(); ++i) {
		const char c = s[i];
		if (i == 8 || i == 13 || i == 18 || i == 23 ? c != '-' : !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
	}
	return true;
}

const zod::Schema& generation_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "id", string()->regex(is_uuid) },
		{ "expectedRevision", number()->int_()->min(0)->max(2'147'483'646) },
		{ "visualIds", union_({ literal("keep"), array(string()->min(1)->max(64), 1, static_cast<double>(kSceneImagesMax)) }) },
		{ "instructions", default_(string()->trim()->max(2000), "") },
	})->strict();
	return *schema;
}

const zod::Schema& auto_update_schema() {
	static const auto schema = zod::object({ { "enabled", zod::boolean() } })->strict();
	return *schema;
}

//safeParse に落ちたら 400 code (detail は付けない)
Json read_body(const RequestContext& ctx, const zod::Schema& schema, const char* code) {
	const auto body = request_json(ctx);
	const Json none(nullptr);
	const zod::Result parsed = zod::safe_parse(schema, body ? &*body : &none);
	if (!parsed.success()) throw AppError::bad_request(code);
	return *parsed.data;
}

//Date の toISOString() (Invalid Date は RangeError)
const std::string& iso_text(const Json& row, const char* key) {
	const Json& value = row.at(key);
	if (!value.is_string()) throw std::runtime_error("RangeError: Invalid time value");
	return value.get_ref<const std::string&>();
}

//--- 1 つの版を画面・出力に渡す形にする (lib/concept-sheet-records.ts) ---

//版が指すビジュアルの画像。中身が版の digest と違う・行が無いものは空にする
Json load_version_images(Connection& db, const std::string& pid, const Json& payload, const Json& refs) {
	const Json* own = prop(payload, "images");
	if (own && !own->is_null()) return *own;
	std::vector<std::string> ids;
	for (const Json& ref : refs) {
		const Json* id = prop(ref, "visualId");
		if (id && id->is_string()) ids.push_back(id->get<std::string>());
	}
	std::map<std::string, Json> by_id;
	for (Json& row : find_visuals(db, pid, ids, true)) by_id.emplace(row.at("id").get<std::string>(), std::move(row));
	Json images = Json::array();
	for (const Json& ref : refs) {
		const Json* id = prop(ref, "visualId");
		const auto row = id && id->is_string() ? by_id.find(id->get<std::string>()) : by_id.end();
		const Json* digest = prop(ref, "digest");
		Json image = Json::object();
		put(image, "label", prop(ref, "label"));
		if (row != by_id.end() && digest && row->second.at("digest") == *digest) {
			for (const char* key : { "dataUrl", "mimeType", "digest" }) image[key] = row->second.at(key);
		} else {
			image["dataUrl"] = "";
			image["mimeType"] = "image/png";
			put(image, "digest", digest);
		}
		images.push_back(std::move(image));
	}
	return images;
}

//版 rv の紙面。無い版なら空。最新版の版の行が無いときは、最新版の行から作る
std::optional<Json> read_record(Connection& db, const Json& head, double rv) {
	auto version = find_version_row(db, head.at("id").get<std::string>(), rv);
	if (!version) {
		if (rv != head.at("latestRv").get<double>()) return std::nullopt;
		const Json& payload = head.at("payload");
		version = Json::object();
		(*version)["rv"] = head.at("latestRv");
		(*version)["kind"] = "migrated";
		(*version)["createdAt"] = head.at("updatedAt");
		(*version)["payload"] = payload;
		(*version)["visualRefs"] = array_or_empty(prop(payload, "visualRefs"));
	}
	const std::string pid = head.at("projectId").get<std::string>();
	const Json& payload = version->at("payload");
	const Json& refs = version->at("visualRefs");
	if (!refs.is_array()) throw std::runtime_error("TypeError: visualRefs is not an array");
	Json images = load_version_images(db, pid, payload, refs);
	const FreshnessBasis basis = read_freshness_basis(db, pid, refs);
	Json out = Json::object();
	out["id"] = head.at("id");
	out["projectId"] = pid;
	out["revision"] = head.at("revision");
	out["updatedAt"] = iso_text(head, "updatedAt");
	out["rv"] = version->at("rv");
	out["latestRv"] = head.at("latestRv");
	out["kind"] = version->at("kind");
	out["createdAt"] = iso_text(*version, "createdAt");
	out["autoUpdate"] = head.at("autoUpdate");
	out["design"] = payload.at("design");
	out["images"] = std::move(images);
	out["visuals"] = refs;
	put(out, "source", prop(payload, "source"));
	out["freshness"] = freshness_of(prop(payload, "source"), refs, basis);
	return out;
}

Reply record_reply(Connection& db, const Json& head, double rv, const char* missing, const std::string& role) {
	auto sheet = read_record(db, head, rv);
	if (!sheet) throw AppError::not_found(missing);
	Json body = Json::object();
	body["sheet"] = std::move(*sheet);
	body["versions"] = list_version_summaries(db, head.at("id").get<std::string>());
	body["canEdit"] = routes::has_role(edit_roles(), role);
	return json_reply(body);
}

//--- ルート ---

Reply list_sheets(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_project(db, pid);
	const Page page = parse_pagination(ctx);
	if (std::trunc(page.limit) != page.limit || std::trunc(page.offset) != page.offset) throw AppError::bad_request("invalid_page");
	std::vector<Json> rows = list_sheet_rows(db, pid, page.limit, page.offset);
	const auto limit = static_cast<std::size_t>(page.limit);
	const bool has_more = rows.size() > limit;
	if (has_more) rows.resize(limit);
	std::erase_if(rows, [](const Json& row) { return !is_current_format(row); });
	//一覧は最新版を出し、画像と紙面を含めない。鮮度は材料を 1 回だけ読んで比べる
	const FreshnessBasis basis = read_freshness_basis(db, pid, all_visual_refs(rows));
	Json items = Json::array();
	for (const Json& row : rows) {
		const Json& payload = row.at("payload");
		const Json& design = payload.at("design");
		Json item = Json::object();
		item["id"] = row.at("id");
		for (const char* key : { "title", "catchcopy", "concept" }) put(item, key, prop(design, key));
		put(item, "sceneLabel", prop(prop(design, "scene"), "label"));
		item["updatedAt"] = iso_text(row, "updatedAt");
		item["rv"] = row.at("latestRv");
		item["autoUpdate"] = row.at("autoUpdate");
		item["freshness"] = freshness_of(prop(payload, "source"), array_or_empty(prop(payload, "visualRefs")), basis);
		items.push_back(std::move(item));
	}
	Json body = Json::object();
	body["canEdit"] = routes::has_role(edit_roles(), role);
	body["hasMore"] = has_more;
	body["items"] = std::move(items);
	return json_reply(body);
}

Reply generation_status(const AppContext& app, const State& state, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	enter_project(*lease, pid);
	const auto scheduled = state.updater ? state.updater->scheduled_at(pid) : std::nullopt;
	Json body = Json::object();
	body["job"] = state.jobs.get(pid);
	body["autoUpdate"] = Json{ { "scheduledAt", scheduled ? Json(*scheduled) : Json(nullptr) } };
	return json_reply(body);
}

Reply get_sheet(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_project(db, pid);
	const auto head = find_sheet_row(db, pid, path_param(ctx, "id"));
	if (!head) throw AppError::not_found("concept_sheet_not_found");
	return record_reply(db, *head, head->at("latestRv").get<double>(), "concept_sheet_not_found", role);
}

Reply get_version(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_project(db, pid);
	const double rv = lapilli::js_math::js_to_number(path_param(ctx, "rv"));
	if (!lapilli::js_math::js_is_integer(rv) || rv < 1) throw AppError::bad_request("invalid_rv");
	const auto head = find_sheet_row(db, pid, path_param(ctx, "id"));
	if (!head) throw AppError::not_found("concept_sheet_not_found");
	return record_reply(db, *head, rv, "concept_sheet_version_not_found", role);
}

//人の作成・作り直しの計画。'keep' は前回の版の候補、それ以外は選んだビジュアル
GenerationPlan plan_manual(Connection& db, const std::string& pid, const Json& input) {
	const std::string id = input.at("id").get<std::string>();
	const auto expected = static_cast<std::int64_t>(input.at("expectedRevision").get<double>());
	const std::string instructions = input.at("instructions").get<std::string>();
	const auto before = find_sheet_row(db, pid, id);
	if ((before ? before->at("revision").get<std::int64_t>() : 0) != expected) throw AppError::conflict("concept_sheet_revision_conflict");
	const Json& visual_ids = input.at("visualIds");
	if (visual_ids.is_string()) {
		if (!before) throw AppError::bad_request("scene_images_required");
		return plan_from_latest(db, pid, id, "regenerate", instructions, current_identity(), expected);
	}
	GenerationPlan plan;
	plan.material = read_material(db, pid);
	assert_material_present(plan.material);
	plan.candidates = resolve_selected_visuals(db, pid, visual_ids.get<std::vector<std::string>>());
	plan.project_id = pid;
	plan.sheet_id = id;
	plan.expected_revision = expected;
	plan.kind = before ? "regenerate" : "create";
	plan.instructions = instructions;
	plan.previous = before ? before->at("payload").at("design") : Json(nullptr);
	plan.actor = current_identity();
	return plan;
}

AstraRunner astra_runner(const StatePtr& state) {
	return [state](const AstraRequest& request) { return run_astra(resolve_codex_bin(), request, &state->cancelled); };
}

Reply generate(const AppContext& app, const StatePtr& state, RequestContext& ctx) {
	std::shared_ptr<const GenerationPlan> plan;
	{
		auto lease = open_db(app);
		Connection& db = *lease;
		const std::string pid = path_param(ctx, "pid");
		routes::require_edit(enter_project(db, pid), edit_roles());
		//生成の要求は候補の id と指示だけ (画像はビジュアルとして先に登録する)
		if (ctx.body.size() > 64 * 1024) throw AppError::bad_request("invalid_concept_sheet_request");
		const Json input = read_body(ctx, generation_schema(), "invalid_concept_sheet_request");
		plan = std::make_shared<const GenerationPlan>(plan_manual(db, pid, input));
	}
	//待たない: 結果は生成の状態に残り、画面は GET /generation で受け取る
	const Jobs::Slot slot = state->jobs.start(plan->project_id, plan->sheet_id, "manual");
	const bool accepted = state->runtime && state->runtime->submit("concept-sheet-generate", [&app, state, plan, slot] {
		state->jobs.run(slot, [&] { run_generation(app, *plan, astra_runner(state)); });
	});
	if (!accepted) {
		//停止の途中か、背景の仕事が溜まりすぎている (Node 版には無い)
		state->jobs.release(slot);
		throw AppError("concept_sheet_generation_busy", 429);
	}
	return json_reply(Json{ { "id", plan->sheet_id }, { "state", "running" } }, 202);
}

Reply put_auto_update(const AppContext& app, const State& state, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	routes::require_edit(enter_project(db, pid), edit_roles());
	const bool enabled = read_body(ctx, auto_update_schema(), "invalid_auto_update").at("enabled").get<bool>();
	const std::string id = path_param(ctx, "id");
	if (!find_sheet_row(db, pid, id)) throw AppError::not_found("concept_sheet_not_found");
	set_auto_update(db, id, pid, enabled);
	record_audit(db, { pid, "concept_sheet.auto_update_setting", "concept_sheet", id, Json{ { "enabled", enabled } } });
	//ON にしたら、古くなっていれば静かな時間の後に作り直す (古くなければ予約が走っても何もしない)
	if (enabled && state.updater) state.updater->notify_change(pid);
	return json_reply(Json{ { "autoUpdate", enabled } });
}

Reply delete_one(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	routes::require_edit(enter_project(db, pid), edit_roles());
	const auto raw = hono_query(ctx.raw_query, "expectedRevision");
	const double expected = raw ? lapilli::js_math::js_to_number(*raw) : std::nan("");
	if (!lapilli::js_math::js_is_integer(expected) || expected < 1) throw AppError::bad_request("expected_revision_required");
	const std::string id = path_param(ctx, "id");
	if (!find_sheet_row(db, pid, id)) throw AppError::not_found("concept_sheet_not_found");
	delete_sheet(db, id, pid, expected);
	record_audit(db, { pid, "concept_sheet.delete", "concept_sheet", id, Json{ { "revision", static_cast<std::int64_t>(expected) } } });
	return json_reply(Json{ { "deleted", true } });
}

std::vector<portus::RouteDef> make_routes(const AppContext& app) {
	const StatePtr state = current_state() ? current_state() : std::make_shared<State>();
	const std::string base = "/api/projects/{pid}/concept-sheets";
	std::vector<portus::RouteDef> r;
	r.emplace_back("GET", base, [&app](RequestContext& ctx) { return list_sheets(app, ctx); });
	//"/{id}" より前に置く (generation を id として読ませない)
	r.emplace_back("GET", base + "/generation", [&app, state](RequestContext& ctx) { return generation_status(app, *state, ctx); });
	r.emplace_back("GET", base + "/{id}", [&app](RequestContext& ctx) { return get_sheet(app, ctx); });
	r.emplace_back("GET", base + "/{id}/versions/{rv}", [&app](RequestContext& ctx) { return get_version(app, ctx); });
	r.emplace_back("POST", base + "/generate", [&app, state](RequestContext& ctx) { return generate(app, state, ctx); });
	r.emplace_back("PUT", base + "/{id}/auto-update", [&app, state](RequestContext& ctx) { return put_auto_update(app, *state, ctx); });
	r.emplace_back("DELETE", base + "/{id}", [&app](RequestContext& ctx) { return delete_one(app, ctx); });
	return r;
}

//--- 背景処理 ---

//突き合わせ用: PRAEFORMA_TEST_AUTO_UPDATE_QUIET_MS で静かな時間を短くする (1〜600000。それ以外は既定の 10 分)
std::chrono::milliseconds quiet_time() {
	const double ms = lapilli::js_math::js_to_number(process_env("PRAEFORMA_TEST_AUTO_UPDATE_QUIET_MS").value_or(""));
	if (!lapilli::js_math::js_is_integer(ms) || ms < 1 || ms > static_cast<double>(kAutoUpdateQuiet.count())) return kAutoUpdateQuiet;
	return std::chrono::milliseconds(static_cast<std::int64_t>(ms));
}

void prepare(AppContext& app, Runtime& runtime) {
	const auto state = std::make_shared<State>();
	state->runtime = &runtime;
	AutoUpdaterDeps deps;
	deps.jobs = &state->jobs;
	deps.find_targets = [&app](const std::string& pid) { return find_outdated_auto_sheets(*open_db(app), pid); };
	deps.find_outdated_projects = [&app] { return find_projects_with_outdated_auto_sheets(*open_db(app)); };
	//state が updater を持つので、ここでは弱く持つ
	deps.regenerate = [&app, weak = std::weak_ptr(state)](const std::string& pid, const std::string& id) {
		const auto held = weak.lock();
		if (!held) throw Cancelled();
		const GenerationPlan plan = plan_from_latest(*open_db(app), pid, id, "auto", "", auto_update_actor());
		run_generation(app, plan, astra_runner(held));
	};
	deps.set_timer = [&runtime](std::chrono::milliseconds delay, std::function<void()> fn) {
		return runtime.after("concept-sheet-auto-update", delay, std::move(fn));
	};
	deps.quiet = quiet_time();
	state->updater = AutoUpdater::create(std::move(deps));
	current_state() = state;
}

void start(Runtime& runtime, const AppContext& app) {
	const StatePtr state = current_state();
	runtime.on_stop([state] {
		events::set_material_listener(nullptr);
		state->updater->stop();
		state->cancelled = true;
	});
	if (!app.db.ok) return;
	events::set_material_listener([updater = state->updater](const std::string& pid) { updater->notify_change(pid); });
	//予約はメモリだけなので、起動時に、自動更新 ON で古くなったシートを持つプロジェクトを予約し直す
	runtime.submit("concept-sheet-reschedule", [state] {
		try {
			state->updater->reschedule_outdated();
		} catch (const std::exception& e) {
			std::fprintf(stderr, "[concept-sheet] auto-update reschedule failed: %s\n", e.what());
		}
	});
}

}

Area concept_sheets() { return { .name = "03-concept-sheets", .prepare = prepare, .routes = make_routes, .start = start }; }

}
