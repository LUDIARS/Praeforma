#include "portus/net.hpp"
#include "lapilli/js_math.hpp"
#include "pf/routes/review_overlay.hpp"
#include <cmath>
#include "pf/routes/generation.hpp"
#include "pf/routes/generation_prompts.hpp"
#include "pf/routes/ux_design.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "lapilli/text.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

const std::vector<std::string>& edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer" };
	return roles;
}
//レビューの操作 (判断・根拠・status='reviewed')
const std::vector<std::string>& review_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "reviewer" };
	return roles;
}

//--- JS の値の扱い ---

//if (value) の真偽
bool js_truthy(const Json* v) {
	if (!v || v->is_null()) return false;
	if (v->is_boolean()) return v->get<bool>();
	if (v->is_number()) {
		const double n = lapilli::json::js_number_value(*v);
		return n != 0 && n == n;
	}
	if (v->is_string()) return !v->get_ref<const std::string&>().empty();
	return true;
}

//a === b (object・配列は別物なので常に false)。nullptr は undefined
bool js_strict_eq(const Json* a, const Json* b) {
	if (!a || !b) return !a && !b;
	if (a->is_number() && b->is_number()) return lapilli::json::js_number_value(*a) == lapilli::json::js_number_value(*b);
	if (a->is_string() && b->is_string()) return a->get_ref<const std::string&>() == b->get_ref<const std::string&>();
	if (a->is_boolean() && b->is_boolean()) return a->get<bool>() == b->get<bool>();
	if (a->is_null() && b->is_null()) return true;
	return false;
}

//value?.[key] (object でなければ undefined)
const Json* prop(const Json& value, const char* key) {
	if (!value.is_object()) return nullptr;
	const auto it = value.find(key);
	return it == value.end() ? nullptr : &*it;
}

//Object.entries(value)。null・undefined は TypeError (Node 版は 500)
std::vector<std::pair<std::string, const Json*>> js_entries(const Json& value) {
	std::vector<std::pair<std::string, const Json*>> out;
	if (value.is_null()) throw std::runtime_error("Cannot convert undefined or null to object");
	if (value.is_object())
		for (const auto& [k, v] : value.items()) out.emplace_back(k, &v);
	else if (value.is_array())
		for (std::size_t i = 0; i < value.size(); ++i) out.emplace_back(std::to_string(i), &value[i]);
	return out;
}

double num(const Json& v) { return lapilli::json::js_number_value(v); }

//--- 入力の形 (routes/ux-design-contracts.ts、shared/design-canvas.ts、shared/scenario-experience.ts) ---

zod::SchemaPtr trimmed(double min, double max) { return zod::string()->trim()->min(min)->max(max); }

zod::SchemaPtr string_list() {
	using namespace zod;
	return default_(array(trimmed(1, 2000), std::nullopt, 100), Json::array());
}

zod::ObjectSchema::Shape scenario_fields() {
	using namespace zod;
	return {
		{ "name", trimmed(1, 200) },
		{ "actor", trimmed(1, 500) },
		{ "category", default_(enum_({ "gameplay", "expression" }), "gameplay") },
		{ "experience", trimmed(1, 4000) },
		{ "visualDirection", default_(string()->max(16000), "") },
		{ "context", default_(string()->max(4000), "") },
		{ "goal", trimmed(1, 4000) },
		{ "successOutcome", trimmed(1, 4000) },
		{ "sourceProjectKey", nullish(trimmed(1, 100)) },
		{ "sourceRefs", default_(array(trimmed(1, 2000), std::nullopt, 50), Json::array()) },
	};
}

const zod::Schema& create_scenario_schema() {
	static const auto schema = zod::object(scenario_fields())->strict();
	return *schema;
}

const zod::Schema& update_scenario_schema() {
	using namespace zod;
	static const auto schema = object(scenario_fields())->strict()->partial()->extend({
		{ "expectedRevision", number()->int_()->positive() },
		{ "status", optional(enum_({ "draft", "reviewed" })) },
	})->strict();
	return *schema;
}

zod::ObjectSchema::Shape use_case_fields() {
	using namespace zod;
	return {
		{ "title", trimmed(1, 200) },
		{ "userIntent", trimmed(1, 4000) },
		{ "trigger", trimmed(1, 2000) },
		{ "preconditions", string_list() },
		{ "successOutcome", trimmed(1, 4000) },
		{ "failureOutcomes", string_list() },
		{ "interruptionRecovery", default_(string()->max(4000), "") },
		{ "ordinal", default_(number()->int_()->min(0), 0) },
	};
}

const zod::Schema& create_use_case_schema() {
	static const auto schema = zod::object(use_case_fields())->strict();
	return *schema;
}

const zod::Schema& update_use_case_schema() {
	using namespace zod;
	static const auto schema = object(use_case_fields())->strict()->partial()->extend({
		{ "expectedRevision", number()->int_()->positive() },
	})->strict();
	return *schema;
}

const zod::Schema& decision_schema() {
	using namespace zod;
	static const auto schema = [] {
		const auto boundary = object({
			{ "name", trimmed(1, 200) },
			{ "responsibility", trimmed(1, 4000) },
			{ "classification", optional(enum_({ "core", "supporting", "generic" })) },
			{ "in_scope", string_list() },
			{ "out_of_scope", string_list() },
			{ "rules", string_list() },
			{ "ubiquitous_language", string_list() },
			{ "interactions", string_list() },
			{ "use_case_ids", default_(array(string()->trim()->min(1), std::nullopt, 100), Json::array()) },
		})->strict();
		return super_refine(object({
			{ "action", enum_({ "accept", "reject", "revise", "split", "merge" }) },
			{ "expected_proposal_revision", number()->int_()->positive() },
			{ "rationale", trimmed(1, 8000) },
			{ "result_boundaries", default_(array(boundary, std::nullopt, 20), Json::array()) },
		})->strict(), [](const Json& v, Context& ctx) {
			const bool reject = v.at("action").get<std::string>() == "reject";
			const bool empty = v.at("result_boundaries").empty();
			if (!reject && empty) ctx.add("result_boundaries_required");
			if (reject && !empty) ctx.add("rejected_boundary_results_forbidden");
		});
	}();
	return *schema;
}

const zod::Schema& evidence_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "targetKind", enum_({ "scenario", "use_case", "proposal" }) },
		{ "targetId", string()->trim()->min(1) },
		{ "kind", enum_({ "implementation", "test", "anatomia", "manual" }) },
		{ "sourceProjectKey", trimmed(1, 100) },
		{ "sourceRevision", trimmed(1, 500) },
		{ "sourceRef", trimmed(1, 2000) },
		{ "status", trimmed(1, 100) },
		{ "expectedScenarioRevision", number()->int_()->positive() },
		{ "expectedUseCaseRevision", nullish(number()->int_()->positive()) },
		{ "expectedCanvasRevision", nullish(number()->int_()->min(0)) },
		{ "payload", default_(record(unknown()), Json::object()) },
	})->strict();
	return *schema;
}

//キャンバスの中の参照の決まり (canvasSchema の superRefine)。問題は出てきた順に積む
void check_canvas_references(const Json& v, zod::Context& ctx) {
	const Json& frames = v.at("frames");
	const Json& elements = v.at("elements");
	const Json& transitions = v.at("transitions");
	const auto id_of = [](const Json& item) { return item.at("id").get<std::string>(); };
	std::set<std::string> frame_ids, element_ids, transition_ids;
	for (const Json& f : frames) frame_ids.insert(id_of(f));
	for (const Json& e : elements) element_ids.insert(id_of(e));
	for (const Json& t : transitions) transition_ids.insert(id_of(t));
	//new Map(...): 同じ id は後のものが勝つ
	std::unordered_map<std::string, const Json*> by_id;
	for (const Json& e : elements) by_id[id_of(e)] = &e;
	const auto lookup = [&](const std::string& id) -> const Json* {
		const auto it = by_id.find(id);
		return it == by_id.end() ? nullptr : it->second;
	};
	if (frame_ids.size() != frames.size()) ctx.add("duplicate_frame_id");
	if (element_ids.size() != elements.size()) ctx.add("duplicate_element_id");
	if (transition_ids.size() != transitions.size()) ctx.add("duplicate_transition_id");
	for (const Json& e : elements) {
		const std::string frame_id = e.at("frame_id").get<std::string>();
		if (!frame_ids.count(frame_id)) ctx.add("unknown_frame:" + frame_id);
		const Json& follow = e.at("follow");
		if (!follow.is_null()) {
			const std::string target = follow.at("target_element_id").get<std::string>();
			if (!element_ids.count(target)) ctx.add("unknown_follow_target:" + target);
			const Json* t = lookup(target);
			if (!t || t->at("frame_id").get<std::string>() != frame_id) ctx.add("cross_frame_follow_target:" + id_of(e));
		}
	}
	for (const Json& e : elements) {
		std::set<std::string> visited;
		const Json* cursor = &e;
		while (cursor && !cursor->at("follow").is_null()) {
			if (visited.count(id_of(*cursor))) {
				ctx.add("follow_cycle:" + id_of(e));
				break;
			}
			visited.insert(id_of(*cursor));
			cursor = lookup(cursor->at("follow").at("target_element_id").get<std::string>());
		}
	}
	for (const Json& t : transitions) {
		const Json& from = t.at("from");
		const std::string from_frame = from.at("frame_id").get<std::string>();
		if (!frame_ids.count(from_frame) || !frame_ids.count(t.at("to_frame_id").get<std::string>())) {
			ctx.add("unknown_transition_frame:" + id_of(t));
		}
		const Json& element_id = from.at("element_id");
		if (!element_id.is_null() && !element_ids.count(element_id.get<std::string>())) {
			ctx.add("unknown_transition_element:" + id_of(t));
		}
		if (!element_id.is_null()) {
			const Json* el = lookup(element_id.get<std::string>());
			if (!el || el->at("frame_id").get<std::string>() != from_frame) ctx.add("transition_element_frame_mismatch:" + id_of(t));
		}
	}
}

zod::SchemaPtr canvas_schema_ptr() {
	using namespace zod;
	static const auto schema = [] {
		const auto position = [] { return number()->finite()->min(-100'000)->max(100'000); };
		const auto size = [] { return number()->finite()->positive()->max(100'000); };
		const auto frame = object({
			{ "scene_ref", optional(object({
				{ "layout_id", trimmed(1, 120) },
				{ "frame_id", trimmed(1, 120) },
				{ "revision", optional(number()->int_()->min(0)) },
			})->strict()) },
			{ "device", optional(enum_({ "unspecified", "desktop", "mobile" })) },
			{ "id", trimmed(1, 120) },
			{ "name", trimmed(1, 200) },
			{ "description", string()->max(4000) },
			{ "states", array(object({
				{ "id", trimmed(1, 120) },
				{ "name", trimmed(1, 200) },
				{ "condition", string()->max(1000) },
				{ "content", string()->max(4000) },
			})->strict(), std::nullopt, 50) },
			{ "x", position() },
			{ "y", position() },
			{ "width", size() },
			{ "height", size() },
			{ "viewport", object({ { "width", size() }, { "height", size() } })->strict() },
		})->strict();
		const auto element = object({
			{ "id", trimmed(1, 120) },
			{ "frame_id", trimmed(1, 120) },
			{ "kind", enum_({ "box", "text", "button", "input", "image", "list" }) },
			{ "label", trimmed(1, 300) },
			{ "x", position() },
			{ "y", position() },
			{ "width", size() },
			{ "height", size() },
			{ "sample_text", nullable(string()->max(2000)) },
			{ "dynamic", nullable(object({
				{ "enabled", boolean() },
				{ "source", nullable(string()->max(500)) },
				{ "update_condition", nullable(string()->max(1000)) },
			})->strict()) },
			{ "follow", nullable(object({
				{ "target_element_id", trimmed(1, 120) },
				{ "condition", trimmed(1, 1000) },
			})->strict()) },
		})->strict();
		const auto transition = object({
			{ "id", trimmed(1, 120) },
			{ "from", object({
				{ "frame_id", trimmed(1, 120) },
				{ "element_id", nullable(trimmed(1, 120)) },
			})->strict() },
			{ "to_frame_id", trimmed(1, 120) },
			{ "trigger", trimmed(1, 1000) },
			{ "label", string()->max(1000) },
		})->strict();
		return super_refine(object({
			{ "expected_revision", number()->int_()->min(0) },
			{ "frames", array(frame, std::nullopt, 200) },
			{ "elements", array(element, std::nullopt, 5000) },
			{ "transitions", array(transition, std::nullopt, 2000) },
		})->strict(), check_canvas_references);
	}();
	return schema;
}

const zod::Schema& canvas_schema() { return *canvas_schema_ptr(); }

//scenarioExperienceIssues: 合わせた後の値で見る (PATCH の一部だけの編集で決まりを抜けない)
std::optional<std::string> experience_issue(const std::string& category, const std::string& experience, const std::string& visual_direction) {
	if (lapilli::text::js_trim(experience).empty()) return "scenario_experience_required";
	if (category == "expression" && lapilli::text::js_trim(visual_direction).empty()) return "scenario_visual_direction_required";
	return std::nullopt;
}

//--- 読み取り (lib/ux-workspace-read.ts) ---

std::vector<Json> select_rows(Connection& db, const db::Table& table, const std::string& rest, const std::vector<std::string>& binds) {
	auto stmt = db.prepare(db::select_from(table) + " " + rest);
	for (std::size_t i = 0; i < binds.size(); ++i) stmt.bind_text(static_cast<int>(i + 1), binds[i]);
	std::vector<Json> rows;
	stmt.for_each([&](const db::Row& row) { rows.push_back(db::read_row(row, table)); });
	return rows;
}

std::optional<Json> select_one(Connection& db, const db::Table& table, const std::string& where, const std::vector<std::string>& binds) {
	auto rows = select_rows(db, table, "WHERE " + where + " LIMIT 1", binds);
	if (rows.empty()) return std::nullopt;
	return std::move(rows.front());
}

Json scenario_in_project(Connection& db, const std::string& pid, const std::string& sid) {
	auto row = select_one(db, db::ux_scenarios(), "(\"ux_scenarios\".\"id\" = ? AND \"ux_scenarios\".\"project_id\" = ?)", { sid, pid });
	if (!row) throw AppError::not_found("ux_scenario_not_found");
	return std::move(*row);
}

Json current_canvas(Connection& db, const std::string& sid) {
	auto row = select_one(db, db::ux_canvases(), "\"ux_canvases\".\"scenario_id\" = ?", { sid });
	if (!row) throw AppError::not_found("ux_canvas_not_found");
	return std::move(*row);
}

//scenarioScenesCurrent: 参照する基のシーンが変わったり消えたりしていないか
bool scenes_current(Connection& db, const std::string& pid, const Json& frames) {
	std::vector<const Json*> refs;
	if (frames.is_array())
		for (const Json& frame : frames)
			if (const Json* ref = prop(frame, "scene_ref"); js_truthy(ref)) refs.push_back(ref);
	if (refs.empty()) return true;
	std::vector<std::string> ids;
	for (const Json* ref : refs) {
		const Json* id = prop(*ref, "layout_id");
		const std::string text = !id ? "" : id->is_string() ? id->get<std::string>() : lapilli::json::stringify(*id);
		if (std::find(ids.begin(), ids.end(), text) == ids.end()) ids.push_back(text);
	}
	std::string in;
	for (std::size_t i = 0; i < ids.size(); ++i) in += i ? ", ?" : "?";
	static const db::Table joined{ "scene_rows", {
		{ "id", "id", db::ColumnKind::text },
		{ "deletedAt", "deleted_at", db::ColumnKind::timestamptz },
		{ "revision", "revision", db::ColumnKind::integer },
		{ "payload", "payload", db::ColumnKind::jsonb },
	} };
	auto stmt = db.prepare("SELECT \"layouts\".\"id\", \"layouts\".\"deleted_at\", \"scene_documents\".\"revision\", \"scene_documents\".\"payload\" "
		"FROM \"layouts\" LEFT JOIN \"scene_documents\" ON (\"scene_documents\".\"layout_id\" = \"layouts\".\"id\" AND "
		"\"scene_documents\".\"project_id\" = ?) WHERE (\"layouts\".\"project_id\" = ? AND \"layouts\".\"id\" IN (" + in + "))");
	stmt.bind_text(1, pid);
	stmt.bind_text(2, pid);
	for (std::size_t i = 0; i < ids.size(); ++i) stmt.bind_text(static_cast<int>(i + 3), ids[i]);
	std::vector<Json> rows;
	stmt.for_each([&](const db::Row& row) { rows.push_back(db::read_row(row, joined)); });
	for (const Json* ref : refs) {
		const Json* row = nullptr;
		for (const Json& r : rows)
			if (js_strict_eq(&r.at("id"), prop(*ref, "layout_id"))) {
				row = &r;
				break;
			}
		if (!row || !row->at("deletedAt").is_null()) return false;
		const Json revision = row->at("revision").is_null() ? Json(0) : row->at("revision");
		if (!js_strict_eq(prop(*ref, "revision"), &revision)) return false;
		const Json& payload = row->at("payload");
		const Json* frame_id = prop(*ref, "frame_id");
		if (js_truthy(&payload)) {
			//payload.canvas.frames.some(...): 形が崩れていれば TypeError (500)
			const Json* canvas = prop(payload, "canvas");
			const Json* list = canvas ? prop(*canvas, "frames") : nullptr;
			if (!list || !list->is_array()) throw std::runtime_error("scene payload has no canvas frames");
			bool found = false;
			for (const Json& f : *list) {
				if (f.is_null()) throw std::runtime_error("scene frame is null");
				if (js_strict_eq(prop(f, "id"), frame_id)) {
					found = true;
					break;
				}
			}
			if (!found) return false;
		} else {
			const Json legacy("legacy-frame");
			if (!js_strict_eq(frame_id, &legacy)) return false;
		}
	}
	return true;
}

//useCaseRevisions (id → 版) が今のユースケースの版と合っているか
bool revisions_match(const Json& recorded, const std::unordered_map<std::string, Json>& current) {
	for (const auto& [id, revision] : js_entries(recorded)) {
		const auto it = current.find(id);
		if (it == current.end() || !js_strict_eq(&it->second, revision)) return false;
	}
	return true;
}

Json read_workspace(Connection& db, const std::string& pid, const std::string& sid) {
	Json scenario = scenario_in_project(db, pid, sid);
	const auto use_cases = select_rows(db, db::ux_use_cases(), "WHERE \"ux_use_cases\".\"scenario_id\" = ? ORDER BY \"ux_use_cases\".\"ordinal\" asc", { sid });
	Json canvas = current_canvas(db, sid);
	const auto analyses = select_rows(db, db::ux_analysis_runs(),
		"WHERE \"ux_analysis_runs\".\"scenario_id\" = ? ORDER BY \"ux_analysis_runs\".\"created_at\" desc", { sid });
	const auto proposals = select_rows(db, db::ux_boundary_proposals(),
		"WHERE \"ux_boundary_proposals\".\"scenario_id\" = ? ORDER BY \"ux_boundary_proposals\".\"created_at\" desc", { sid });
	//ULID は作った時刻の順に増えるので、createdAt が同じでも最新の判断が先頭に来る
	const auto decisions = select_rows(db, db::ux_boundary_decisions(), "WHERE \"ux_boundary_decisions\".\"scenario_id\" = ? "
		"ORDER BY \"ux_boundary_decisions\".\"created_at\" desc, \"ux_boundary_decisions\".\"id\" desc", { sid });
	const auto evidence = select_rows(db, db::ux_evidence(), "WHERE \"ux_evidence\".\"scenario_id\" = ? "
		"ORDER BY \"ux_evidence\".\"recorded_at\" desc, \"ux_evidence\".\"id\" desc", { sid });
	std::unordered_map<std::string, Json> use_case_revisions;
	for (const Json& u : use_cases) use_case_revisions[u.at("id").get<std::string>()] = u.at("revision");
	const bool scenes_ok = scenes_current(db, pid, canvas.at("frames"));
	Json proposal_items = Json::array();
	for (const Json& proposal : proposals) {
		const Json* analysis = nullptr;
		//new Map(analyses.map(...)): 同じ id は後のものが勝つ
		for (const Json& a : analyses)
			if (a.at("id") == proposal.at("analysisId")) analysis = &a;
		const bool is_current = analysis && js_strict_eq(&analysis->at("scenarioRevision"), &scenario.at("revision")) &&
			revisions_match(analysis->at("useCaseRevisions"), use_case_revisions);
		const Json* latest = nullptr;
		for (const Json& d : decisions)
			if (d.at("proposalId") == proposal.at("id")) {
				latest = &d;
				break;
			}
		Json item = proposal;
		if (latest) {
			bool core = false;
			const Json& result = latest->at("resultBoundaries");
			if (result.is_array())
				for (const Json& b : result)
					if (const Json* c = prop(b, "classification"); c && c->is_string() && c->get<std::string>() == "core") core = true;
			item["status"] = latest->at("action") == "reject" ? "rejected" : core ? "accepted" : "externalized";
		}
		item["isCurrent"] = is_current;
		proposal_items.push_back(std::move(item));
	}
	Json evidence_items = Json::array();
	for (const Json& e : evidence) {
		bool stale = !scenes_ok || !js_strict_eq(&e.at("scenarioRevision"), &scenario.at("revision"));
		if (!stale && e.at("targetKind") == "use_case") {
			const auto it = use_case_revisions.find(e.at("targetId").get<std::string>());
			stale = it == use_case_revisions.end() || !js_strict_eq(&e.at("useCaseRevision"), &it->second);
		}
		if (!stale && !e.at("canvasRevision").is_null()) stale = !js_strict_eq(&e.at("canvasRevision"), &canvas.at("revision"));
		Json item = e;
		item["isStale"] = stale;
		evidence_items.push_back(std::move(item));
	}
	Json out = Json::object();
	out["scenario"] = std::move(scenario);
	out["useCases"] = Json(use_cases);
	out["canvas"] = std::move(canvas);
	out["latestAnalysis"] = analyses.empty() ? Json(nullptr) : analyses.front();
	out["proposals"] = std::move(proposal_items);
	out["decisions"] = Json(decisions);
	out["evidence"] = std::move(evidence_items);
	return out;
}

//--- 書き込みの部品 ---

//Drizzle と同じ: 文字列はそのまま、数は String(n)、真偽は 'true'/'false'、jsonb は JSON.stringify、null は NULL
void bind_value(db::Statement& stmt, int index, const Json& value, bool jsonb) {
	if (value.is_null()) stmt.bind_null(index);
	else if (jsonb) stmt.bind_text(index, lapilli::json::stringify(value));
	else if (value.is_string()) stmt.bind_text(index, value.get<std::string>());
	else if (value.is_number()) stmt.bind_number(index, num(value));
	else if (value.is_boolean()) stmt.bind_text(index, value.get<bool>() ? "true" : "false");
	else stmt.bind_text(index, lapilli::json::stringify(value));
}

struct Col {
	const char* key;	//入力のキー
	const char* column;
	bool jsonb = false;
};

//update(table).set({ ...fields, revision, updatedAt }).where(...).returning(): key があるものだけを列に入れる
std::optional<Json> update_returning(Connection& db, const db::Table& table, const Json& data, const std::vector<Col>& columns,
	double revision, const std::string& where, const std::vector<std::string>& where_values) {
	std::string set;
	std::vector<std::pair<const Json*, bool>> values;
	for (const Col& c : columns) {
		const Json* v = field(data, c.key);
		if (!v) continue;
		set += std::string("\"") + c.column + "\" = ?, ";
		values.emplace_back(v, c.jsonb);
	}
	set += "\"revision\" = ?, \"updated_at\" = ?";
	std::string returning;
	for (const auto& col : table.columns) returning += (returning.empty() ? "" : ", ") + ("\"" + col.name + "\"");
	auto stmt = db.prepare("UPDATE \"" + table.name + "\" SET " + set + " WHERE " + where + " RETURNING " + returning);
	int i = 1;
	for (const auto& [v, jsonb] : values) bind_value(stmt, i++, *v, jsonb);
	stmt.bind_number(i++, revision);
	stmt.bind_text(i++, now_timestamp());
	for (const std::string& w : where_values) stmt.bind_text(i++, w);
	return stmt.first([&](const db::Row& row) { return db::read_row(row, table); });
}

std::string returning_all(const db::Table& table) {
	std::string out;
	for (const auto& col : table.columns) out += (out.empty() ? "" : ", ") + ("\"" + col.name + "\"");
	return out;
}

//--- ルート ---

Reply list_scenarios(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, all_roles());
	const auto rows = select_rows(db, db::ux_scenarios(), "WHERE \"ux_scenarios\".\"project_id\" = ? ORDER BY \"ux_scenarios\".\"updated_at\" desc", { pid });
	return json_reply(Json{ { "items", Json(rows) } });
}

Reply create_scenario(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const Json data = parse_body(ctx, create_scenario_schema(), "bad_body");
	if (auto issue = experience_issue(data.at("category").get<std::string>(), data.at("experience").get<std::string>(),
			data.at("visualDirection").get<std::string>())) {
		throw AppError::bad_request(*issue);
	}
	const std::string actor = local_identity().user_id;
	const std::string id = new_ulid();
	//シナリオと空のキャンバスを 1 つの取引で作る (createScenarioWithCanvas)。同じ名前は一意制約で 500
	in_transaction(db, [&] {
		auto insert = db.prepare("INSERT INTO \"ux_scenarios\" (\"id\", \"project_id\", \"name\", \"actor\", \"category\", \"experience\", "
			"\"visual_direction\", \"context\", \"goal\", \"success_outcome\", \"source_project_key\", \"source_refs\", \"created_by\") "
			"VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
		insert.bind_text(1, id);
		insert.bind_text(2, pid);
		int i = 3;
		for (const char* key : { "name", "actor", "category", "experience", "visualDirection", "context", "goal", "successOutcome" })
			bind_value(insert, i++, data.at(key), false);
		const Json* key = field(data, "sourceProjectKey");
		bind_value(insert, i++, key ? *key : Json(nullptr), false);
		bind_value(insert, i++, data.at("sourceRefs"), true);
		insert.bind_text(i++, actor);
		insert.run();
		auto canvas = db.prepare("INSERT INTO \"ux_canvases\" (\"scenario_id\", \"revision\", \"updated_by\") VALUES (?, ?, ?)");
		canvas.bind_text(1, id);
		canvas.bind_int64(2, 1);
		canvas.bind_text(3, actor);
		canvas.run();
	});
	record_audit(db, { pid, "ux_scenario.create", "ux_scenario", id, std::nullopt });
	auto row = select_one(db, db::ux_scenarios(), "\"ux_scenarios\".\"id\" = ?", { id });
	return json_reply(Json{ { "scenario", row ? *row : Json(nullptr) } }, 201);
}

Reply get_workspace(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, all_roles());
	return json_reply(Json{ { "workspace", read_workspace(db, pid, path_param(ctx, "scenarioId")) } });
}

Reply update_scenario(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = require_role(db, pid, edit_roles());
	const std::string sid = path_param(ctx, "scenarioId");
	const Json scenario = scenario_in_project(db, pid, sid);
	const Json data = parse_body(ctx, update_scenario_schema(), "bad_body");
	const auto merged = [&](const char* key) {
		const Json* v = field(data, key);
		return (v ? *v : scenario.at(key)).get<std::string>();
	};
	if (auto issue = experience_issue(merged("category"), merged("experience"), merged("visualDirection"))) throw AppError::bad_request(*issue);
	//status='reviewed' は人がレビューしたという主張なので、本文の編集とは別にレビューの役割へ絞る
	if (field(data, "status") && !has_role(review_roles(), role)) throw AppError::forbidden("ux_scenario_status_requires_review_role");
	const double expected = num(data.at("expectedRevision"));
	auto updated = update_returning(db, db::ux_scenarios(), data, {
		{ "name", "name" }, { "actor", "actor" }, { "category", "category" }, { "experience", "experience" },
		{ "visualDirection", "visual_direction" }, { "context", "context" }, { "goal", "goal" }, { "successOutcome", "success_outcome" },
		{ "sourceProjectKey", "source_project_key" }, { "sourceRefs", "source_refs", true }, { "status", "status" },
	}, expected + 1, "(\"ux_scenarios\".\"id\" = ? AND \"ux_scenarios\".\"revision\" = ?)", { sid, lapilli::json::number_to_js_string(expected) });
	if (!updated) throw AppError::conflict("ux_scenario_revision_conflict");
	record_audit(db, { pid, "ux_scenario.update", "ux_scenario", sid, Json{ { "revision", updated->at("revision") } } });
	return json_reply(Json{ { "scenario", *updated } });
}

Reply create_use_case(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string sid = path_param(ctx, "scenarioId");
	scenario_in_project(db, pid, sid);
	const Json data = parse_body(ctx, create_use_case_schema(), "bad_body");
	const std::string id = new_ulid();
	auto insert = db.prepare("INSERT INTO \"ux_use_cases\" (\"id\", \"scenario_id\", \"title\", \"user_intent\", \"trigger\", \"preconditions\", "
		"\"success_outcome\", \"failure_outcomes\", \"interruption_recovery\", \"ordinal\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) RETURNING " +
		returning_all(db::ux_use_cases()));
	insert.bind_text(1, id);
	insert.bind_text(2, sid);
	bind_value(insert, 3, data.at("title"), false);
	bind_value(insert, 4, data.at("userIntent"), false);
	bind_value(insert, 5, data.at("trigger"), false);
	bind_value(insert, 6, data.at("preconditions"), true);
	bind_value(insert, 7, data.at("successOutcome"), false);
	bind_value(insert, 8, data.at("failureOutcomes"), true);
	bind_value(insert, 9, data.at("interruptionRecovery"), false);
	bind_value(insert, 10, data.at("ordinal"), false);
	const auto created = insert.first([](const db::Row& row) { return db::read_row(row, db::ux_use_cases()); });
	record_audit(db, { pid, "ux_use_case.create", "ux_use_case", id, std::nullopt });
	return json_reply(Json{ { "use_case", created ? *created : Json(nullptr) } }, 201);
}

Reply update_use_case(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string sid = path_param(ctx, "scenarioId");
	const std::string uid = path_param(ctx, "useCaseId");
	scenario_in_project(db, pid, sid);
	const Json data = parse_body(ctx, update_use_case_schema(), "bad_body");
	const double expected = num(data.at("expectedRevision"));
	auto updated = update_returning(db, db::ux_use_cases(), data, {
		{ "title", "title" }, { "userIntent", "user_intent" }, { "trigger", "trigger" }, { "preconditions", "preconditions", true },
		{ "successOutcome", "success_outcome" }, { "failureOutcomes", "failure_outcomes", true },
		{ "interruptionRecovery", "interruption_recovery" }, { "ordinal", "ordinal" },
	}, expected + 1, "(\"ux_use_cases\".\"id\" = ? AND \"ux_use_cases\".\"scenario_id\" = ? AND \"ux_use_cases\".\"revision\" = ?)",
		{ uid, sid, lapilli::json::number_to_js_string(expected) });
	if (!updated) throw AppError::conflict("ux_use_case_revision_conflict");
	record_audit(db, { pid, "ux_use_case.update", "ux_use_case", uid, Json{ { "revision", updated->at("revision") } } });
	return json_reply(Json{ { "useCase", *updated } });
}

Reply put_canvas(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string sid = path_param(ctx, "scenarioId");
	scenario_in_project(db, pid, sid);
	const Json data = parse_body(ctx, canvas_schema(), "bad_body");
	//assertScenarioSceneReferences: 別 project の場面は入れない (削除済みは残してよい)
	{
		std::vector<std::string> ids;
		for (const Json& frame : data.at("frames"))
			if (const Json* ref = prop(frame, "scene_ref")) {
				const std::string id = ref->at("layout_id").get<std::string>();
				if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
			}
		if (!ids.empty()) {
			std::string in;
			for (std::size_t i = 0; i < ids.size(); ++i) in += i ? ", ?" : "?";
			auto stmt = db.prepare("SELECT \"id\" FROM \"layouts\" WHERE (\"layouts\".\"project_id\" = ? AND \"layouts\".\"id\" IN (" + in + "))");
			stmt.bind_text(1, pid);
			for (std::size_t i = 0; i < ids.size(); ++i) stmt.bind_text(static_cast<int>(i + 2), ids[i]);
			std::set<std::string> known;
			stmt.for_each([&](const db::Row& row) { known.insert(std::string(row.text(0))); });
			for (const std::string& id : ids)
				if (!known.count(id)) throw AppError::bad_request("scenario_scene_not_in_project");
		}
	}
	const double expected = num(data.at("expected_revision"));
	auto stmt = db.prepare("UPDATE \"ux_canvases\" SET \"revision\" = ?, \"frames\" = ?, \"elements\" = ?, \"transitions\" = ?, \"updated_by\" = ?, "
		"\"updated_at\" = ? WHERE (\"ux_canvases\".\"scenario_id\" = ? AND \"ux_canvases\".\"revision\" = ?) RETURNING " + returning_all(db::ux_canvases()));
	stmt.bind_number(1, expected + 1);
	bind_value(stmt, 2, data.at("frames"), true);
	bind_value(stmt, 3, data.at("elements"), true);
	bind_value(stmt, 4, data.at("transitions"), true);
	stmt.bind_text(5, local_identity().user_id);
	stmt.bind_text(6, now_timestamp());
	stmt.bind_text(7, sid);
	stmt.bind_number(8, expected);
	const auto updated = stmt.first([](const db::Row& row) { return db::read_row(row, db::ux_canvases()); });
	if (!updated) throw AppError::conflict("ux_canvas_revision_conflict");
	return json_reply(Json{ { "canvas", *updated } });
}

Reply create_decision(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, review_roles());
	const std::string sid = path_param(ctx, "scenarioId");
	const std::string proposal_id = path_param(ctx, "proposalId");
	const Json scenario = scenario_in_project(db, pid, sid);
	const Json data = parse_body(ctx, decision_schema(), "bad_body");
	auto proposal = select_one(db, db::ux_boundary_proposals(),
		"(\"ux_boundary_proposals\".\"id\" = ? AND \"ux_boundary_proposals\".\"scenario_id\" = ?)", { proposal_id, sid });
	if (!proposal) throw AppError::not_found("ux_boundary_proposal_not_found");
	if (!js_strict_eq(&proposal->at("revision"), &data.at("expected_proposal_revision"))) {
		throw AppError::conflict("ux_boundary_proposal_revision_conflict");
	}
	const auto analysis = select_one(db, db::ux_analysis_runs(), "\"ux_analysis_runs\".\"id\" = ?", { proposal->at("analysisId").get<std::string>() });
	if (!analysis || !js_strict_eq(&analysis->at("scenarioRevision"), &scenario.at("revision"))) throw AppError::conflict("ux_analysis_stale");
	{
		std::unordered_map<std::string, Json> current;
		for (const Json& u : select_rows(db, db::ux_use_cases(), "WHERE \"ux_use_cases\".\"scenario_id\" = ?", { sid }))
			current[u.at("id").get<std::string>()] = u.at("revision");
		if (!revisions_match(analysis->at("useCaseRevisions"), current)) throw AppError::conflict("ux_analysis_stale");
	}
	//asBoundarySnapshots: 分類が無ければ提案の分類
	Json boundaries = Json::array();
	for (const Json& b : data.at("result_boundaries")) {
		const Json* classification = field(b, "classification");
		boundaries.push_back(Json{
			{ "name", b.at("name") },
			{ "responsibility", b.at("responsibility") },
			{ "classification", classification ? *classification : proposal->at("classification") },
			{ "in_scope", b.at("in_scope") },
			{ "out_of_scope", b.at("out_of_scope") },
			{ "rules", b.at("rules") },
			{ "ubiquitous_language", b.at("ubiquitous_language") },
			{ "interactions", b.at("interactions") },
			{ "use_case_ids", b.at("use_case_ids") },
		});
	}
	{
		std::set<std::string> allowed, names;
		const Json& ids = analysis->at("useCaseIds");
		if (!ids.is_array()) throw std::runtime_error("useCaseIds is not iterable");
		for (const Json& id : ids)
			if (id.is_string()) allowed.insert(id.get<std::string>());
		bool mismatch = false;
		for (const Json& b : boundaries) {
			names.insert(b.at("name").get<std::string>());
			for (const Json& id : b.at("use_case_ids"))
				if (!allowed.count(id.get<std::string>())) mismatch = true;
		}
		if (names.size() != boundaries.size() || mismatch) throw AppError::bad_request("decision_boundary_reference_mismatch");
	}
	const std::string action = data.at("action").get<std::string>();
	bool core = false;
	for (const Json& b : boundaries)
		if (b.at("classification") == "core") core = true;
	const std::string next_status = action == "reject" ? "rejected" : core ? "accepted" : "externalized";
	const std::string decision_id = new_ulid();
	auto insert = db.prepare("INSERT INTO \"ux_boundary_decisions\" (\"id\", \"scenario_id\", \"proposal_id\", \"action\", \"proposal_revision\", "
		"\"rationale\", \"result_boundaries\", \"decided_by\") VALUES (?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT DO NOTHING RETURNING \"id\"");
	insert.bind_text(1, decision_id);
	insert.bind_text(2, sid);
	insert.bind_text(3, proposal_id);
	insert.bind_text(4, action);
	bind_value(insert, 5, proposal->at("revision"), false);
	bind_value(insert, 6, data.at("rationale"), false);
	bind_value(insert, 7, boundaries, true);
	insert.bind_text(8, local_identity().user_id);
	//一意制約 (同じ提案の同じ版) に当たったら 409
	if (!insert.first([](const db::Row&) { return true; })) throw AppError::conflict("ux_boundary_already_decided");
	record_audit(db, { pid, "ux_boundary.decide", "ux_boundary_proposal", proposal_id, Json{ { "action", action }, { "status", next_status } } });
	const auto decision = select_one(db, db::ux_boundary_decisions(), "\"ux_boundary_decisions\".\"id\" = ?", { decision_id });
	Json projected = *proposal;
	projected["status"] = next_status;
	return json_reply(Json{ { "decision", decision ? *decision : Json(nullptr) }, { "proposal", projected } }, 201);
}

Reply create_evidence(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, review_roles());
	const std::string sid = path_param(ctx, "scenarioId");
	const Json scenario = scenario_in_project(db, pid, sid);
	const Json data = parse_body(ctx, evidence_schema(), "bad_body");
	if (!js_strict_eq(&scenario.at("revision"), &data.at("expectedScenarioRevision"))) throw AppError::conflict("ux_scenario_revision_conflict");
	const std::string target_kind = data.at("targetKind").get<std::string>();
	const std::string target_id = data.at("targetId").get<std::string>();
	Json use_case_revision(nullptr);
	if (target_kind == "scenario" && target_id != sid) throw AppError::bad_request("evidence_target_mismatch");
	if (target_kind == "use_case") {
		const auto use_case = select_one(db, db::ux_use_cases(), "(\"ux_use_cases\".\"id\" = ? AND \"ux_use_cases\".\"scenario_id\" = ?)", { target_id, sid });
		if (!use_case) throw AppError::bad_request("evidence_target_mismatch");
		if (!js_strict_eq(field(data, "expectedUseCaseRevision"), &use_case->at("revision"))) throw AppError::conflict("ux_use_case_revision_conflict");
		use_case_revision = use_case->at("revision");
	}
	if (target_kind == "proposal") {
		const auto proposal = select_one(db, db::ux_boundary_proposals(),
			"(\"ux_boundary_proposals\".\"id\" = ? AND \"ux_boundary_proposals\".\"scenario_id\" = ?)", { target_id, sid });
		if (!proposal) throw AppError::bad_request("evidence_target_mismatch");
	}
	Json canvas_revision(nullptr);
	if (const Json* expected = field(data, "expectedCanvasRevision"); expected && !expected->is_null()) {
		const Json canvas = current_canvas(db, sid);
		if (!js_strict_eq(&canvas.at("revision"), expected)) throw AppError::conflict("ux_canvas_revision_conflict");
		canvas_revision = canvas.at("revision");
	}
	auto insert = db.prepare("INSERT INTO \"ux_evidence\" (\"id\", \"scenario_id\", \"target_kind\", \"target_id\", \"kind\", \"source_project_key\", "
		"\"source_revision\", \"source_ref\", \"status\", \"scenario_revision\", \"use_case_revision\", \"canvas_revision\", \"payload\", \"recorded_by\") "
		"VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT DO NOTHING RETURNING " + returning_all(db::ux_evidence()));
	insert.bind_text(1, new_ulid());
	insert.bind_text(2, sid);
	int i = 3;
	for (const char* key : { "targetKind", "targetId", "kind", "sourceProjectKey", "sourceRevision", "sourceRef", "status" })
		bind_value(insert, i++, data.at(key), false);
	bind_value(insert, i++, scenario.at("revision"), false);
	bind_value(insert, i++, use_case_revision, false);
	bind_value(insert, i++, canvas_revision, false);
	bind_value(insert, i++, data.at("payload"), true);
	insert.bind_text(i++, local_identity().user_id);
	//同じ出どころの根拠 (一意制約) は 409
	auto created = insert.first([](const db::Row& row) { return db::read_row(row, db::ux_evidence()); });
	if (!created) throw AppError::conflict("ux_evidence_already_recorded");
	(*created)["isStale"] = false;
	return json_reply(Json{ { "evidence", *created } }, 201);
}


const zod::Schema& image_apply_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "expected_canvas_revision", number()->int_()->min(0) },
		{ "candidate_ids", array(string()->trim()->min(1), 1, 8) },
	})->strict();
	return *schema;
}

//{ ...value }: object はそのまま写し、配列は位置をキーにする。それ以外 (null・数など) は何も写さない
Json js_spread(const Json* value) {
	if (value && value->is_object()) return *value;
	Json out = Json::object();
	if (value && value->is_array())
		for (std::size_t i = 0; i < value->size(); ++i) out[std::to_string(i)] = (*value)[i];
	return out;
}

//Map のキーの比べ方 (SameValueZero)。nullptr は undefined。object・配列は同じものでなければ別
bool same_key(const Json* a, const Json* b) {
	if (!a || !b) return !a && !b;
	if (a->is_object() || a->is_array() || b->is_object() || b->is_array()) return a == b;
	return js_strict_eq(a, b);
}

// UX の境界候補用の読み取りだけ。連携先と資格情報はサーバーの設定に限る。
Json domain_organization(const std::string& repo) {
	auto base = process_env("PRAEFORMA_ANATOMIA_URL").value_or(process_env("ANATOMIA_URL").value_or(""));
	if (base.empty())
		throw AppError("anatomia_unconfigured", 503);
	bool first = true, slash = false;
	for (char c : repo) {
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
			first = false;
		else if (!first && c == '/' && !slash) {
			first = true;
			slash = true;
		} else if (first || std::string_view("._-").find(c) == std::string_view::npos)
			throw AppError::bad_request("bad_anatomia_repo");
	}
	if (first)
		throw AppError::bad_request("bad_anatomia_repo");
	while (!base.empty() && base.back() == '/')
		base.pop_back();
	portus::FetchRequest req;
	req.timeout_ms = 15000;
	req.headers = {{"accept", "application/json"}};
	auto token = process_env("PRAEFORMA_ANATOMIA_TOKEN").value_or("");
	if (!token.empty())
		req.headers.emplace_back("authorization", "Bearer " + token);
	std::string body;
	try {
		auto res = portus::fetch(base + "/api/projects/" + uri_component(repo) + "/domain-organization", req);
		if (!res.ok())
			throw AppError("anatomia_upstream_failed", 502, Json{{"status", res.status}});
		body = res.body;
	} catch (const AppError&) {
		throw;
	} catch (const std::exception&) {
		throw AppError("anatomia_unreachable", 502);
	}
	Json data;
	try {
		data = lapilli::json::parse(body);
	} catch (const std::exception&) {
		throw AppError("anatomia_bad_payload", 502);
	}
	if (!data.is_object() || !data["domains"].is_array())
		throw AppError("anatomia_bad_payload", 502);
	auto domains = Json::array();
	for (auto& d : data["domains"]) {
		if (!d.is_object() || !d["id"].is_string() || !d["name"].is_string() ||
			(d["implementationStatus"] != "implemented" && d["implementationStatus"] != "missing"))
			throw AppError("anatomia_bad_payload", 502);
		domains.push_back(Json{{"id", d["id"]},
							   {"name", d["name"]},
							   {"purpose", d["purpose"].is_string() ? d["purpose"] : Json("")},
							   {"implementationStatus", d["implementationStatus"]}});
	}
	return Json{{"domains", domains}, {"knowledgeHead", data["knowledgeHead"].is_string() ? data["knowledgeHead"] : Json()}};
}

Json boundaries(const AppContext& app, const Json& scenario, const Json& cases, const Json& domains, const Json& note) {
	using namespace zod;
	using lapilli::json::stringify;
	std::string prompt = prompts::boundary;
	prompt += "UXシナリオ: " + stringify(scenario) + "\nユースケース: " + stringify(cases) +
			  "\nAnatomia既存ドメイン: " + stringify(domains) + "\n";
	if (js_truthy(&note))
		prompt += "人間の補足: " + note.get<std::string>() + "\n";
	prompt += prompts::response;
	auto raw = generation::extract(generation::run(generation::Mode::boundary, prompt, app));
	auto list = default_(array(string()->trim()->min(1)->max(1000), std::nullopt, 30), Json::array());
	auto candidate = object({{"name", trimmed(1, 200)},
							 {"purpose", trimmed(1, 4000)},
							 {"classification", enum_({"core", "supporting", "generic"})},
							 {"use_case_ids", array(string()->trim()->min(1), 1)},
							 {"responsibilities", list},
							 {"business_rules", list},
							 {"in_scope", list},
							 {"out_of_scope", list},
							 {"collaborations", list},
							 {"assumptions", list},
							 {"unresolved_questions", list},
							 {"alternatives", list},
							 {"confidence", number()->min(0)->max(1)},
							 {"rationale", trimmed(1, 4000)},
							 {"existing_domain_refs", list}})
						 ->strict();
	auto parsed = safe_parse(*object({{"candidates", array(candidate, 1, 12)}})->strict(), &raw);
	if (!parsed.success())
		throw AppError("ux_analysis_failed", 502);
	std::set<std::string> names;
	auto check = [](const Json& ids, const Json& rows) {
		for (const auto& id : ids)
			if (std::none_of(rows.begin(), rows.end(), [&](const Json& r) { return r.at("id") == id; }))
				throw AppError("llm_boundary_reference_mismatch", 502);
	};
	for (const auto& c : parsed.data->at("candidates")) {
		if (!names.insert(c.at("name").get<std::string>()).second)
			throw AppError("llm_boundary_reference_mismatch", 502);
		check(c.at("use_case_ids"), cases);
		check(c.at("existing_domain_refs"), domains);
	}
	return parsed.data->at("candidates");
}

void complete_analysis(Connection& db, const std::string& sid, const std::string& id, const Json& head,
					   const Json& candidates) {
	in_transaction(db, [&] {
		for (const auto& c : candidates) {
			auto insert = db.prepare(
				"INSERT INTO "
				"ux_boundary_proposals(id,analysis_id,scenario_id,use_case_ids,name,purpose,classification,responsibilities,"
				"business_rules,in_scope,out_of_scope,collaborations,assumptions,unresolved_questions,alternatives,"
				"confidence,rationale,existing_domain_refs) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
			insert.bind_all(new_ulid(), id, sid);
			int pos = 4;
			for (auto key :
				 {"use_case_ids", "name", "purpose", "classification", "responsibilities", "business_rules", "in_scope",
				  "out_of_scope", "collaborations", "assumptions", "unresolved_questions", "alternatives"}) {
				bind_value(insert, pos++, c.at(key), c.at(key).is_array());
			}
			insert.bind_number(16, std::floor(num(c.at("confidence")) * 100 + 0.5));
			bind_value(insert, 17, c.at("rationale"), false);
			bind_value(insert, 18, c.at("existing_domain_refs"), true);
			insert.run();
		}
		auto update = db.prepare("UPDATE ux_analysis_runs SET status='completed',anatomia_source_revision=?,completed_at=? "
								 "WHERE id=? AND status='running' RETURNING id");
		bind_value(update, 1, head, false);
		update.bind_text(2, now_timestamp());
		update.bind_text(3, id);
		if (!update.first([](const db::Row&) { return true; }))
			throw AppError::conflict("ux_analysis_stale");
	});
}

template <class F> Reply record_failure(Connection& db, const std::string& id, bool image, F work) {
	auto fail = [&](const std::string& code) {
		try {
			auto update = db.prepare(std::string("UPDATE ") + (image ? "ux_image_analyses" : "ux_analysis_runs") +
									 " SET status='error',error_code=?,completed_at=? WHERE id=?");
			update.bind_all(code, now_timestamp(), id);
			update.run();
		} catch (const std::exception&) { /* The original error is authoritative. */
		}
	};
	try {
		return work();
	} catch (const AppError& error) {
		fail(error.error());
		throw;
	} catch (const std::exception&) {
		fail("ux_analysis_failed");
		throw AppError(image ? "image_analysis_failed" : "ux_analysis_failed", 502);
	}
}

Reply boundary_analysis(const AppContext& app, RequestContext& ctx) {
	using namespace zod;
	auto lease = open_db(app);
	auto& db = *lease;
	auto pid = path_param(ctx, "pid"), sid = path_param(ctx, "scenarioId");
	require_role(db, pid, review_roles());
	auto scenario = scenario_in_project(db, pid, sid);
	static const auto schema = object({{"expected_revision", number()->int_()->positive()},
								 {"use_case_ids", optional(array(string()->trim()->min(1), std::nullopt, 100))},
								 {"note", nullish(string()->max(8000))},
								 {"visibility", default_(enum_({"public", "sensitive"}), "sensitive")}})
							 ->strict();
	auto data = parse_body(ctx, *schema, "bad_body");
	if (scenario.at("revision") != data.at("expected_revision"))
		throw AppError::conflict("ux_scenario_revision_conflict");
	auto load = [&] { return select_rows(db, db::ux_use_cases(), "WHERE scenario_id = ?", {sid}); };
	std::set<std::string> wanted;
	if (data.contains("use_case_ids"))
		wanted = data.at("use_case_ids").get<std::set<std::string>>();
	Json cases = Json::array(), ids = Json::array(), revs = Json::object();
	for (const auto& row : load()) {
		auto key = row.at("id").get<std::string>();
		if (data.contains("use_case_ids") && !wanted.contains(key))
			continue;
		ids.push_back(key);
		revs[key] = row.at("revision");
		cases.push_back(row);
	}
	if (cases.empty() || (data.contains("use_case_ids") && cases.size() != wanted.size()))
		throw AppError::bad_request("unknown_or_empty_use_case_selection");
	auto project = db.prepare("SELECT anatomia_repo FROM projects WHERE id=?");
	project.bind_all(pid);
	auto repo = project.first([](const db::Row& r) { return r.optional_text(0).value_or(""); }).value_or("");
	if (repo.empty())
		throw AppError::conflict("anatomia_repo_unset");
	auto id = new_ulid();
	auto insert = db.prepare("INSERT INTO "
							 "ux_analysis_runs(id,scenario_id,scenario_revision,use_case_ids,use_case_revisions,note,"
							 "visibility,status,requested_by) VALUES(?,?,?,?,?,?,?,'running',?)");
	insert.bind_all(id, sid, num(scenario.at("revision")), lapilli::json::stringify(ids), lapilli::json::stringify(revs));
	bind_value(insert, 6, data["note"], false);
	bind_value(insert, 7, data.at("visibility"), false);
	insert.bind_text(8, local_identity().user_id);
	insert.run();
	return record_failure(db, id, false, [&] {
		auto organization = domain_organization(repo);
		auto candidates = boundaries(app, scenario, cases, organization.at("domains"), data.at("note"));
		auto current = scenario_in_project(db, pid, sid);
		Json revisions = Json::object();
		for (const auto& row : load())
			revisions[row.at("id").get<std::string>()] = row.at("revision");
		if (scenario.at("revision") != current.at("revision"))
			throw AppError::conflict("ux_analysis_stale");
		for (auto it = revs.begin(); it != revs.end(); ++it)
			if (revisions[it.key()] != it.value())
				throw AppError::conflict("ux_analysis_stale");
		complete_analysis(db, sid, id, organization.at("knowledgeHead"), candidates);
		record_audit(db, {pid, "ux_boundary.analysis", "ux_analysis", id, Json{{"proposal_count", candidates.size()}}});
		auto analysis = select_one(db, db::ux_analysis_runs(), "id = ?", {id});
		auto proposals = select_rows(db, db::ux_boundary_proposals(), "WHERE analysis_id = ?", {id});
		return json_reply(Json{{"analysis", analysis.value()}, {"proposals", proposals}}, 201);
	});
}

Reply image_analysis(const AppContext& app, RequestContext& ctx) {
	if (ctx.body.size() > 11 * 1024 * 1024)
		throw AppError("image_request_too_large", 413);
	auto lease = open_db(app);
	auto& db = *lease;
	auto pid = path_param(ctx, "pid"), sid = path_param(ctx, "scenarioId");
	require_role(db, pid, edit_roles());
	scenario_in_project(db, pid, sid);
	auto file = generation::multipart(ctx);
	auto revision = lapilli::js_math::js_to_number(file.revision.value_or("NaN"));
	if (!std::isfinite(revision) || revision < 0 || std::floor(revision) != revision)
		throw AppError::bad_request("expected_canvas_revision_required");
	if (current_canvas(db, sid).at("revision") != revision)
		throw AppError::conflict("ux_canvas_revision_conflict");
	if (!file.image)
		throw AppError::bad_request("image_required");
	if (file.image->size() > 10 * 1024 * 1024)
		throw AppError("image_request_too_large", 413);
	auto id = new_ulid();
	auto insert =
		db.prepare("INSERT INTO ux_image_analyses(id,scenario_id,base_canvas_revision,image_fingerprint,status,requested_by) "
				   "VALUES(?,?,?,'pending','running',?)");
	insert.bind_all(id, sid, revision, local_identity().user_id);
	insert.run();
	return record_failure(db, id, true, [&] {
		auto result = generation::analyze(app, file);
		auto update = db.prepare(
			"UPDATE ux_image_analyses SET image_fingerprint=?,status='completed',candidates=?,completed_at=? WHERE id=?");
		update.bind_all(result.at("fingerprint").get<std::string>(), lapilli::json::stringify(result.at("candidates")),
						now_timestamp(), id);
		update.run();
		auto analysis = select_one(db, db::ux_image_analyses(), "id = ?", {id});
		return json_reply(Json{{"analysis", analysis.value()}, {"candidates", result.at("candidates")}}, 201);
	});
}

//POST /scenarios/:scenarioId/canvas/image-analysis/:analysisId/apply: 画像解析の候補を新しい画面としてキャンバスへ足す
Reply apply_image_analysis(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, edit_roles());
	const std::string sid = path_param(ctx, "scenarioId");
	scenario_in_project(db, pid, sid);
	const Json data = parse_body(ctx, image_apply_schema(), "bad_body");
	const auto analysis = select_one(db, db::ux_image_analyses(),
		"(\"ux_image_analyses\".\"id\" = ? AND \"ux_image_analyses\".\"scenario_id\" = ?)", { path_param(ctx, "analysisId"), sid });
	if (!analysis || analysis->at("status") != "completed") throw AppError::not_found("ux_image_analysis_not_ready");
	const Json& candidates = analysis->at("candidates");
	std::set<std::string> selected_ids;
	for (const Json& id : data.at("candidate_ids")) selected_ids.insert(id.get<std::string>());
	if (selected_ids.size() != data.at("candidate_ids").size()) throw AppError::bad_request("duplicate_image_candidate");
	//candidates.filter(c => selectedIds.has(c.id)): 配列でない・null の候補は TypeError (500)
	if (!candidates.is_array()) throw std::runtime_error("candidates.filter is not a function");
	std::vector<const Json*> selected;
	for (const Json& candidate : candidates) {
		if (candidate.is_null()) throw std::runtime_error("candidate is null");
		const Json* id = prop(candidate, "id");
		if (id && id->is_string() && selected_ids.count(id->get<std::string>())) selected.push_back(&candidate);
	}
	if (selected.size() != selected_ids.size()) throw AppError::bad_request("unknown_image_candidate");
	const Json canvas = current_canvas(db, sid);
	if (!js_strict_eq(&canvas.at("revision"), &data.at("expected_canvas_revision"))) throw AppError::conflict("ux_canvas_revision_conflict");
	if (!js_strict_eq(&canvas.at("revision"), &analysis->at("baseCanvasRevision"))) throw AppError::conflict("ux_image_analysis_stale");
	const Json& applied = canvas.at("appliedImageAnalysisIds");
	if (applied.is_array())
		for (const Json& id : applied)
			if (js_strict_eq(&id, &analysis->at("id"))) throw AppError::conflict("ux_image_analysis_already_applied");
	Json frames = canvas.at("frames").is_array() ? canvas.at("frames") : Json::array();
	Json elements = canvas.at("elements").is_array() ? canvas.at("elements") : Json::array();
	const std::string analysis_id = analysis->at("id").get<std::string>();
	for (std::size_t index = 0; index < selected.size(); ++index) {
		const Json& candidate = *selected[index];
		const std::string frame_id = "image-" + analysis_id + "-" + std::to_string(index);
		const Json* list = prop(candidate, "elements");
		if (!list || !list->is_array()) throw std::runtime_error("candidate.elements.map is not a function");
		//new Map(elements.map(e => [e.id, ulid()])): 同じ id は後の ulid が勝つ
		std::vector<const Json*> keys;
		std::vector<std::string> ulids;
		for (const Json& element : *list) {
			if (element.is_null()) throw std::runtime_error("element is null");
			keys.push_back(prop(element, "id"));
			ulids.push_back(new_ulid());
		}
		const auto lookup = [&](const Json* key) -> std::optional<std::string> {
			std::optional<std::string> found;
			for (std::size_t j = 0; j < keys.size(); ++j)
				if (same_key(keys[j], key)) found = ulids[j];
			return found;
		};
		Json frame = js_spread(prop(candidate, "frame"));
		frame["id"] = frame_id;
		frames.push_back(std::move(frame));
		for (std::size_t k = 0; k < list->size(); ++k) {
			const Json& element = (*list)[k];
			Json out = js_spread(&element);
			const auto id = lookup(keys[k]);
			if (id) out["id"] = *id;
			else out.erase("id");
			out["frame_id"] = frame_id;
			const Json* follow = prop(element, "follow");
			if (js_truthy(follow)) {
				const auto target = lookup(prop(*follow, "target_element_id"));
				if (!target) throw AppError("image_candidate_reference_invalid", 502);
				Json f = js_spread(follow);
				f["target_element_id"] = *target;
				out["follow"] = std::move(f);
			} else {
				out["follow"] = nullptr;
			}
			elements.push_back(std::move(out));
		}
	}
	//足した後のキャンバスを canvasSchema で検査する (候補が崩れていれば 400)
	Json merged_input = Json::object();
	merged_input["expected_revision"] = canvas.at("revision");
	merged_input["frames"] = std::move(frames);
	merged_input["elements"] = std::move(elements);
	merged_input["transitions"] = canvas.at("transitions");
	const auto parsed = zod::safe_parse(canvas_schema(), &merged_input);
	if (!parsed.success()) throw AppError::bad_request("bad_body", parsed.flatten());
	const Json& merged = *parsed.data;
	Json applied_ids = applied.is_array() ? applied : Json::array();
	applied_ids.push_back(analysis_id);
	const double revision = num(canvas.at("revision"));
	auto stmt = db.prepare("UPDATE \"ux_canvases\" SET \"revision\" = ?, \"frames\" = ?, \"elements\" = ?, \"applied_image_analysis_ids\" = ?, "
		"\"updated_by\" = ?, \"updated_at\" = ? WHERE (\"ux_canvases\".\"scenario_id\" = ? AND \"ux_canvases\".\"revision\" = ?) RETURNING " +
		returning_all(db::ux_canvases()));
	stmt.bind_number(1, revision + 1);
	bind_value(stmt, 2, merged.at("frames"), true);
	bind_value(stmt, 3, merged.at("elements"), true);
	bind_value(stmt, 4, applied_ids, true);
	stmt.bind_text(5, local_identity().user_id);
	stmt.bind_text(6, now_timestamp());
	stmt.bind_text(7, sid);
	stmt.bind_number(8, revision);
	const auto updated = stmt.first([](const db::Row& row) { return db::read_row(row, db::ux_canvases()); });
	if (!updated) throw AppError::conflict("ux_canvas_revision_conflict");
	return json_reply(Json{ { "canvas", *updated } });
}
}

zod::SchemaPtr design_canvas_schema() { return canvas_schema_ptr(); }

Json review_workspace(Connection& db, const std::string& pid, const std::string& sid) {
	return read_workspace(db, pid, sid);
}

std::vector<portus::RouteDef> ux_design_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string base = "/api/projects/{pid}/ux-design/scenarios";
	r.emplace_back("GET", base, [&app](RequestContext& ctx) { return list_scenarios(app, ctx); });
	r.emplace_back("POST", base, [&app](RequestContext& ctx) { return create_scenario(app, ctx); });
	r.emplace_back("GET", base + "/{scenarioId}/workspace", [&app](RequestContext& ctx) { return get_workspace(app, ctx); });
	r.emplace_back("PATCH", base + "/{scenarioId}", [&app](RequestContext& ctx) { return update_scenario(app, ctx); });
	r.emplace_back("POST", base + "/{scenarioId}/use-cases", [&app](RequestContext& ctx) { return create_use_case(app, ctx); });
	r.emplace_back("PATCH", base + "/{scenarioId}/use-cases/{useCaseId}", [&app](RequestContext& ctx) { return update_use_case(app, ctx); });
	r.emplace_back("PUT", base + "/{scenarioId}/canvas", [&app](RequestContext& ctx) { return put_canvas(app, ctx); });
	r.emplace_back("POST", base + "/{scenarioId}/proposals/{proposalId}/decisions", [&app](RequestContext& ctx) { return create_decision(app, ctx); });
	r.emplace_back("POST", base + "/{scenarioId}/evidence", [&app](RequestContext& ctx) { return create_evidence(app, ctx); });
	r.emplace_back("POST", base + "/{scenarioId}/analysis",
				   [&app](RequestContext& ctx) { return boundary_analysis(app, ctx); });
	r.emplace_back("POST", base + "/{scenarioId}/canvas/image-analysis",
				   [&app](RequestContext& ctx) { return image_analysis(app, ctx); });
	r.emplace_back("POST", base + "/{scenarioId}/canvas/image-analysis/{analysisId}/apply",
				   [&app](RequestContext& ctx) { return apply_image_analysis(app, ctx); });
	return r;
}

}
