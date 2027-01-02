// Domain: declared-frontend
//UX の記録: 体験の流れ (場面) と感情曲線、そこから引く仕様の原則
#include <algorithm>
#include <array>

#include "pf/areas/a13_frontend/operations.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::frontend {

namespace {

using http::AppError;

const Json kProjectHead = { { "id", "text" }, { "name", "text" } };
const Json kPrincipleLink = { { "id", "text" }, { "code", "text" }, { "title", "text" } };

std::int64_t integer(const Json& input, const char* name, std::int64_t other) {
	const auto it = input.find(name);
	return it == input.end() || !it->is_number() ? other : it->get<std::int64_t>();
}

void audit(Call& call, const std::string& project, const std::string& action, const std::string& kind, const std::string& id) {
	http::record_audit(call.db(), { .project_id = project, .action = action, .target_kind = kind, .target_id = id, .meta = std::nullopt });
}

//書き換える前に、見ていた版のままかを確かめる。行も押さえる
struct Kept {
	std::int64_t revision = 0;
	std::string state;
	std::int64_t ordinal = 0;
};
Kept keep(Call& call, const char* table, const std::string& project, const std::string& id) {
	const bool stage = std::string_view(table) == "ux_journey_stages";
	auto stmt = call.db().prepare("SELECT revision, " + std::string(stage ? "'', ordinal" : "state, 0") + " FROM " + table + " WHERE project_id = ? AND id = ? FOR UPDATE");
	stmt.bind_all(project, id);
	const auto found = stmt.first([](const db::Row& row) { return Kept{ row.int64(0), std::string(row.text(1)), row.int64(2) }; });
	if (!found) throw AppError::not_found(stage ? "stage_not_found" : "principle_not_found");
	if (const std::int64_t seen = integer(call.input, "revision", found->revision); seen != found->revision) throw AppError::conflict("changed_by_other");
	return *found;
}

//--- 体験の流れ ---

Json projects(Call& call) {
	const auto& who = http::current_identity();
	auto stmt = call.db().prepare("SELECT json_build_object('id', p.id, 'name', p.name, 'updated_at', " + iso_sql("p.updated_at") + ", "
		"'stages', (SELECT count(*) FROM ux_journey_stages j WHERE j.project_id = p.id), "
		"'principles', (SELECT count(*) FROM spec_principles r WHERE r.project_id = p.id AND r.state = 'adopted'), "
		"'specs', (SELECT count(*) FROM specs s WHERE s.project_id = p.id AND s.deleted_at IS NULL))::text FROM projects p WHERE p.deleted_at IS NULL"
		+ std::string(who.service ? "" : " AND EXISTS (SELECT 1 FROM project_members m WHERE m.project_id = p.id AND m.user_id = ?)") + " ORDER BY p.updated_at DESC, p.id LIMIT 300");
	if (!who.service) stmt.bind_all(who.user_id);
	return Json{ { "projects", json_rows(stmt) } };
}

//感情曲線から、画面が推し量らずに済む読み取りを出す
Json curve_of(const Json& stages) {
	const auto one = [](const Json& stage) { return Json{ { "id", stage["id"] }, { "name", stage["name"] }, { "valence", stage["valence"] }, { "emotion", stage["emotion"] } }; };
	Json out = Json::object();	//無い物は欄ごと出さない
	if (stages.empty()) return out;
	const auto value = [](const Json& stage) { return stage["valence"].get<int>(); };
	out["peak"] = one(*std::ranges::max_element(stages, {}, value));
	out["low"] = one(*std::ranges::min_element(stages, {}, value));
	int worst = 0, widest = 1;
	for (std::size_t i = 0; i < stages.size(); ++i) {
		if (i > 0) {
			const int fell = value(stages[i - 1]) - value(stages[i]);
			if (fell > worst) {
				worst = fell;
				out["drop"] = Json{ { "from", stages[i - 1]["name"] }, { "to", stages[i]["name"] }, { "by", fell } };
			}
		}
		if (stages[i]["observed"].is_null()) continue;
		const int gap = value(stages[i]) - stages[i]["observed"].get<int>();
		if (std::abs(gap) > widest) {
			widest = std::abs(gap);
			out["off"] = Json{ { "name", stages[i]["name"] }, { "aimed", stages[i]["valence"] }, { "observed", stages[i]["observed"] } };
		}
	}
	return out;
}

Json show_ux(Call& call) {
	const std::string project = call.project();
	auto head = call.db().prepare("SELECT json_build_object('id', id, 'name', name, 'catchcopy', ux_catchcopy, 'target', ux_target, 'experience', ux_experience, 'goal', ux_goal, "
		"'story', ux_story, 'emotions', ux_emotions)::text FROM projects WHERE id = ?");
	head.bind_all(project);
	Json about = json_row(head).value_or(Json::object());
	auto stmt = call.db().prepare("SELECT json_build_object('id', j.id, 'ordinal', j.ordinal, 'name', j.name, 'phase', j.phase, 'action', j.action, 'scene_ref', j.scene_ref, "
		"'emotion', j.emotion, 'valence', j.valence, 'cause', j.cause, 'observed', j.observed, 'revision', j.revision, 'principles', "
		"COALESCE((SELECT json_agg(json_build_object('id', p.id, 'code', p.code, 'title', p.title) ORDER BY p.code) FROM spec_principle_grounds g "
		"JOIN spec_principles p ON p.id = g.principle_id WHERE g.stage_id = j.id AND p.state <> 'retired'), '[]'::json))::text "
		"FROM ux_journey_stages j WHERE j.project_id = ? ORDER BY j.ordinal");
	stmt.bind_all(project);
	Json stages = json_rows(stmt);
	const auto loose = std::ranges::count_if(stages, [](const Json& stage) { return stage["principles"].empty(); });
	const auto observed = std::ranges::count_if(stages, [](const Json& stage) { return !stage["observed"].is_null(); });
	return Json{ { "project", { { "id", about["id"] }, { "name", about["name"] } } }, { "about", std::move(about) }, { "curve", curve_of(stages) },
		{ "counts", { { "stages", stages.size() }, { "without_principle", loose }, { "observed", observed } } }, { "stages", std::move(stages) }, { "can_edit", call.can_edit() } };
}

Json save_stage(Call& call) {
	const std::string project = call.project(true), id = call.text("id");
	const Json& input = call.input;
	std::string saved = id;
	routes::in_transaction(call.db(), [&] {
		routes::lock_row(call.db(), "projects", project);
		if (!id.empty()) keep(call, "ux_journey_stages", project, id);
		else {
			saved = http::new_ulid();
			auto made = call.db().prepare("INSERT INTO ux_journey_stages(id, project_id, ordinal, name, valence, created_by) "
				"SELECT ?, ?, COALESCE(MAX(ordinal), 0) + 1, '', 0, ? FROM ux_journey_stages WHERE project_id = ?");
			made.bind_all(saved, project, http::current_identity().user_id, project);
			made.run();
		}
		auto stmt = call.db().prepare("UPDATE ux_journey_stages SET name = ?, phase = ?, action = ?, scene_ref = ?, emotion = ?, valence = ?, cause = ?, observed = ?, "
			"revision = revision + ?, updated_at = now() WHERE id = ?");
		stmt.bind_all(call.text("name"), call.text("phase"), call.text("action"), call.text("scene_ref"), call.text("emotion"), integer(input, "valence", 0), call.text("cause"), 0,
			id.empty() ? 0 : 1, saved);
		if (!input.contains("observed") || !input["observed"].is_number()) stmt.bind_null(8);
		else stmt.bind_int64(8, integer(input, "observed", 0));
		stmt.run();
	});
	audit(call, project, id.empty() ? "ux.stage.create" : "ux.stage.update", "ux_stage", saved);
	return Json{ { "id", saved } };
}

Json move_stage(Call& call) {
	const std::string project = call.project(true), id = call.text("id");
	const bool up = call.text("way") == "up";
	bool moved = false;
	routes::in_transaction(call.db(), [&] {
		routes::lock_row(call.db(), "projects", project);
		const Kept stage = keep(call, "ux_journey_stages", project, id);
		auto next = call.db().prepare(std::string("SELECT id, ordinal FROM ux_journey_stages WHERE project_id = ? AND ordinal ") + (up ? "< ? ORDER BY ordinal DESC" : "> ? ORDER BY ordinal") + " LIMIT 1");
		next.bind_all(project, stage.ordinal);
		const auto other = next.first([](const db::Row& row) { return std::pair(std::string(row.text(0)), row.int64(1)); });
		if (!other) return;
		auto set = call.db().prepare("UPDATE ux_journey_stages SET ordinal = ? WHERE id = ?");
		set.bind_all(other->second, id);
		set.run();
		set.bind_all(stage.ordinal, other->first);
		set.run();
		moved = true;
	});
	return Json{ { "moved", moved } };
}

Json remove_stage(Call& call) {
	const std::string project = call.project(true), id = call.text("id");
	routes::in_transaction(call.db(), [&] {
		keep(call, "ux_journey_stages", project, id);
		auto stmt = call.db().prepare("DELETE FROM ux_journey_stages WHERE id = ?");
		stmt.bind_all(id);
		stmt.run();
	});
	audit(call, project, "ux.stage.delete", "ux_stage", id);
	return Json{ { "removed", true } };
}

//--- 仕様の原則 ---

Json list_principles(Call& call) {
	const std::string project = call.project();
	auto stmt = call.db().prepare("SELECT json_build_object('id', p.id, 'code', p.code, 'title', p.title, 'statement', p.statement, 'reason', p.reason, 'state', p.state, "
		"'revision', p.revision, 'adopted_at', " + iso_sql("p.adopted_at") + ", 'stages', COALESCE((SELECT json_agg(json_build_object('id', j.id, 'ordinal', j.ordinal, 'name', j.name, "
		"'emotion', j.emotion, 'valence', j.valence) ORDER BY j.ordinal) FROM spec_principle_grounds g JOIN ux_journey_stages j ON j.id = g.stage_id WHERE g.principle_id = p.id), '[]'::json), "
		"'specs', COALESCE((SELECT json_agg(json_build_object('id', s.id, 'code', s.code, 'title', s.title, 'stance', f.stance, 'stale', " + kStaleSql + ") ORDER BY s.code) "
		"FROM spec_principle_follows f JOIN specs s ON s.id = f.spec_id WHERE f.principle_id = p.id AND s.deleted_at IS NULL), '[]'::json))::text "
		"FROM spec_principles p WHERE p.project_id = ? ORDER BY array_position(ARRAY['adopted', 'draft', 'retired'], p.state), p.code");
	stmt.bind_all(project);
	Json principles = json_rows(stmt);
	for (Json& one : principles) {
		const auto count = [&](const char* stance) { return std::ranges::count_if(one["specs"], [&](const Json& spec) { return spec["stance"] == stance; }); };
		one["follows"] = count("follows");
		one["conflicts"] = count("conflicts");
		one["stale"] = std::ranges::count_if(one["specs"], [](const Json& spec) { return spec["stale"] == true; });
		one["no_stage"] = one["state"] != "retired" && one["stages"].empty();
		one["no_spec"] = one["state"] == "adopted" && one["specs"].empty();
	}
	return Json{ { "project", project_head(call.db(), project) }, { "principles", std::move(principles) }, { "can_edit", call.can_edit() } };
}

Json save_principle(Call& call) {
	const std::string project = call.project(true), id = call.text("id");
	std::string saved = id;
	try {
		routes::in_transaction(call.db(), [&] {
			routes::lock_row(call.db(), "projects", project);
			if (!id.empty()) {
				//採用した原則は仕様の決まりなので、下書きへ戻してから直す
				if (keep(call, "spec_principles", project, id).state != "draft") throw AppError::conflict("adopted_principle_is_fixed");
				auto stmt = call.db().prepare("UPDATE spec_principles SET code = ?, title = ?, statement = ?, reason = ?, revision = revision + 1, updated_at = now() WHERE id = ?");
				stmt.bind_all(call.text("code"), call.text("title"), call.text("statement"), call.text("reason"), id);
				stmt.run();
			} else {
				saved = http::new_ulid();
				auto stmt = call.db().prepare("INSERT INTO spec_principles(id, project_id, code, title, statement, reason, created_by) VALUES(?, ?, ?, ?, ?, ?, ?)");
				stmt.bind_all(saved, project, call.text("code"), call.text("title"), call.text("statement"), call.text("reason"), http::current_identity().user_id);
				stmt.run();
			}
			if (!call.input.contains("stages")) return;
			auto clear = call.db().prepare("DELETE FROM spec_principle_grounds WHERE principle_id = ?");
			clear.bind_all(saved);
			clear.run();
			for (const Json& stage : call.input["stages"]) {
				if (!routes::in_project(call.db(), "ux_journey_stages", project, stage.get<std::string>())) throw AppError::not_found("stage_not_found");
				auto add = call.db().prepare("INSERT INTO spec_principle_grounds(principle_id, stage_id) VALUES(?, ?) ON CONFLICT DO NOTHING");
				add.bind_all(saved, stage.get<std::string>());
				add.run();
			}
		});
	} catch (const db::PgError& e) {
		if (db::is_unique_violation(e)) throw AppError::conflict("code_taken");
		throw;
	}
	audit(call, project, id.empty() ? "principle.create" : "principle.update", "principle", saved);
	return Json{ { "id", saved } };
}

//下書き ⇄ 採用、採用 → 引退。採用する時に、根拠の場面があるかを確かめる
Json set_state(Call& call, const std::string& from, const std::string& to) {
	const std::string project = call.project(true), id = call.text("id");
	routes::in_transaction(call.db(), [&] {
		if (keep(call, "spec_principles", project, id).state != from) throw AppError::conflict("principle_state_changed");
		if (to == "adopted") {
			auto grounds = call.db().prepare("SELECT 1 FROM spec_principle_grounds WHERE principle_id = ? LIMIT 1");
			grounds.bind_all(id);
			if (!grounds.first([](const db::Row&) { return true; })) throw AppError::conflict("principle_without_stage");
		}
		auto stmt = call.db().prepare("UPDATE spec_principles SET state = ?, adopted_by = CASE WHEN ? = 'adopted' THEN ? ELSE adopted_by END, "
			"adopted_at = CASE WHEN ? = 'adopted' THEN now() ELSE adopted_at END, updated_at = now() WHERE id = ?");
		stmt.bind_all(to, to, http::current_identity().user_id, to, id);
		stmt.run();
	});
	audit(call, project, "principle." + to, "principle", id);
	return Json{ { "state", to } };
}

Json remove_principle(Call& call) {
	const std::string project = call.project(true), id = call.text("id");
	routes::in_transaction(call.db(), [&] {
		if (keep(call, "spec_principles", project, id).state != "draft") throw AppError::conflict("adopted_principle_is_fixed");
		auto stmt = call.db().prepare("DELETE FROM spec_principles WHERE id = ?");
		stmt.bind_all(id);
		stmt.run();
	});
	audit(call, project, "principle.delete", "principle", id);
	return Json{ { "removed", true } };
}

}

std::vector<ScreenOperation> ux_operations() {
	const Json point = { { "id", "text" }, { "name", "text" }, { "valence", "integer" }, { "emotion", "text" } };
	const Json one = { { "project?", "text:40" }, { "id", "text:40" }, { "revision?", "integer" } };
	const auto op = [](std::string name, Level level, std::string about, Json input, Json output, std::function<Json(Call&)> run) {
		return ScreenOperation{ .name = std::move(name), .level = level, .about = std::move(about), .input = std::move(input), .output = std::move(output), .run = std::move(run), .input_schema = {}, .output_schema = {} };
	};
	return {
		op("projects.list", Level::read, "見てよいプロジェクト。最後に動いた物から", Json::object(),
			{ { "projects", Json::array({ { { "id", "text" }, { "name", "text" }, { "updated_at", "iso" }, { "stages", "integer" }, { "principles", "integer" }, { "specs", "integer" } } }) } }, projects),
		op("ux.show", Level::read, "UX の記録。体験の流れの場面、感情曲線、場面から引いた原則。project を省くと、最後に動いた物", { { "project?", "text:40" } },
			{ { "project", kProjectHead },
				{ "about", { { "id", "text" }, { "name", "text" }, { "catchcopy", "text" }, { "target", "text" }, { "experience", "text" }, { "goal", "text" }, { "story", "text" }, { "emotions", "text" } } },
				{ "curve", { { "peak?", point }, { "low?", point }, { "drop?", { { "from", "text" }, { "to", "text" }, { "by", "integer" } } },
					{ "off?", { { "name", "text" }, { "aimed", "integer" }, { "observed", "integer" } } } } },
				{ "counts", { { "stages", "integer" }, { "without_principle", "integer" }, { "observed", "integer" } } },
				{ "stages", Json::array({ { { "id", "text" }, { "ordinal", "integer" }, { "name", "text" }, { "phase", "text" }, { "action", "text" }, { "scene_ref", "text" }, { "emotion", "text" },
					{ "valence", "integer" }, { "cause", "text" }, { "observed", "integer?" }, { "revision", "integer" }, { "principles", Json::array({ kPrincipleLink }) } } }) },
				{ "can_edit", "flag" } }, show_ux),
		op("ux.stage.save", Level::write, "場面を足すか直す。valence は感情のねらいの値 (-5 から 5)、observed は遊んだ人の実測", { { "project?", "text:40" }, { "id?", "text:40" }, { "revision?", "integer" },
			{ "name", "text:80" }, { "phase?", "text:40" }, { "action?", "text:1000" }, { "scene_ref?", "text:120" }, { "emotion?", "text:60" }, { "valence", "integer" }, { "cause?", "text:1000" }, { "observed?", "integer?" } },
			{ { "id", "text" } }, [](Call& call) {
				for (const char* name : { "valence", "observed" }) if (std::abs(integer(call.input, name, 0)) > 5) throw AppError::bad_request("valence_out_of_range");
				if (call.text("name").empty()) throw AppError::bad_request("name_required");
				return save_stage(call);
			}),
		op("ux.stage.move", Level::write, "場面の順を 1 つ動かす", { { "project?", "text:40" }, { "id", "text:40" }, { "way", "=up|down" } }, { { "moved", "flag" } }, move_stage),
		op("ux.stage.remove", Level::human, "場面を消す。原則の根拠からも外れる", one, { { "removed", "flag" } }, remove_stage),
		op("principles.list", Level::read, "仕様の原則と、根拠の場面、従う仕様", { { "project?", "text:40" } },
			{ { "project", kProjectHead }, { "principles", Json::array({ { { "id", "text" }, { "code", "text" }, { "title", "text" }, { "statement", "text" }, { "reason", "text" },
				{ "state", "=draft|adopted|retired" }, { "revision", "integer" }, { "adopted_at", "iso?" },
				{ "stages", Json::array({ { { "id", "text" }, { "ordinal", "integer" }, { "name", "text" }, { "emotion", "text" }, { "valence", "integer" } } }) },
				{ "specs", Json::array({ { { "id", "text" }, { "code", "text" }, { "title", "text" }, { "stance", "=follows|conflicts" }, { "stale", "flag" } } }) },
				{ "follows", "integer" }, { "conflicts", "integer" }, { "stale", "integer" }, { "no_stage", "flag" }, { "no_spec", "flag" } } }) }, { "can_edit", "flag" } }, list_principles),
		op("principles.save", Level::write, "原則の下書きを作るか直す。stages は根拠の場面の id。採用した物は、下書きへ戻してから直す", { { "project?", "text:40" }, { "id?", "text:40" }, { "revision?", "integer" },
			{ "code", "text:20" }, { "title", "text:120" }, { "statement", "text:2000" }, { "reason?", "text:2000" }, { "stages?", Json::array({ "text:40" }) } }, { { "id", "text" } }, [](Call& call) {
				for (const char* name : { "code", "title", "statement" }) if (call.text(name).empty()) throw AppError::bad_request(std::string(name) + "_required");
				return save_principle(call);
			}),
		op("principles.adopt", Level::human, "原則を採用して、仕様の決まりにする。根拠の場面が要る", one, { { "state", "text" } }, [](Call& call) { return set_state(call, "draft", "adopted"); }),
		op("principles.reopen", Level::human, "採用した原則を下書きへ戻す。従う仕様は見直しになる", one, { { "state", "text" } }, [](Call& call) { return set_state(call, "adopted", "draft"); }),
		op("principles.retire", Level::human, "採用した原則を引退させる。仕様の決まりから外れる", one, { { "state", "text" } }, [](Call& call) { return set_state(call, "adopted", "retired"); }),
		op("principles.remove", Level::human, "原則の下書きを消す", one, { { "removed", "flag" } }, remove_principle),
	};
}

}
