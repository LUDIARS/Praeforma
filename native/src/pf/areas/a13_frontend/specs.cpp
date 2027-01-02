// Domain: declared-frontend
//仕様: 体系 (structured) と断片 (fragment)、仕様と原則の関係
#include <algorithm>
#include <map>

#include "pf/areas/a13_frontend/operations.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::frontend {

namespace {

using http::AppError;

constexpr int kMaxSpecs = 1000;
constexpr int kMaxFragments = 200;

const char* kPrinciplesSql =
	"COALESCE((SELECT json_agg(json_build_object('id', p.id, 'code', p.code, 'title', p.title, 'statement', p.statement, 'state', p.state, 'stance', f.stance, 'note', f.note, "
	"'decided_by', f.decided_by, 'decided_at', to_char(f.decided_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS.MS\"Z\"'), "
	"'stale', f.spec_version <> s.version OR f.principle_revision <> p.revision OR p.state <> 'adopted', "
	"'stages', COALESCE((SELECT json_agg(json_build_object('id', j.id, 'ordinal', j.ordinal, 'name', j.name, 'emotion', j.emotion, 'valence', j.valence) ORDER BY j.ordinal) "
	"FROM spec_principle_grounds g JOIN ux_journey_stages j ON j.id = g.stage_id WHERE g.principle_id = p.id), '[]'::json)) ORDER BY p.code) "
	"FROM spec_principle_follows f JOIN spec_principles p ON p.id = f.principle_id WHERE f.spec_id = s.id), '[]'::json)";

//食い違い > 見直し > 原則なし > 従う。1 つの仕様に 1 つだけ付ける
std::string mark_of(const Json& principles) {
	if (principles.empty()) return "none";
	if (std::ranges::any_of(principles, [](const Json& one) { return one["stance"] == "conflicts"; })) return "conflicts";
	return std::ranges::any_of(principles, [](const Json& one) { return one["stale"] == true; }) ? "stale" : "follows";
}

Json list_specs(Call& call) {
	const std::string project = call.project();
	auto stmt = call.db().prepare("SELECT json_build_object('id', s.id, 'code', s.code, 'title', s.title, 'status', s.status, 'priority', s.priority, 'category', s.category, "
		"'version', s.version, 'updated_at', " + iso_sql("s.updated_at") + ", 'principles', " + kPrinciplesSql + ")::text FROM specs s "
		"WHERE s.project_id = ? AND s.deleted_at IS NULL ORDER BY s.code LIMIT ?");
	stmt.bind_all(project, kMaxSpecs);
	Json specs = json_rows(stmt);
	Json counts{ { "all", specs.size() }, { "follows", 0 }, { "stale", 0 }, { "conflicts", 0 }, { "none", 0 } };
	for (Json& spec : specs) {
		const std::string mark = mark_of(spec["principles"]);
		spec["mark"] = mark;
		counts[mark] = counts[mark].get<int>() + 1;
		for (Json& one : spec["principles"]) one = Json{ { "id", one["id"] }, { "code", one["code"] }, { "title", one["title"] }, { "stance", one["stance"] }, { "stale", one["stale"] } };
	}
	auto head = call.db().prepare("SELECT major || '.' || minor || '.' || patch FROM spec_version_heads WHERE project_id = ?");
	head.bind_all(project);
	const auto version = head.first([](const db::Row& row) { return std::string(row.text(0)); });
	return Json{ { "project", project_head(call.db(), project) }, { "version", version ? Json(*version) : Json(nullptr) }, { "counts", std::move(counts) }, { "specs", std::move(specs) } };
}

Json show_spec(Call& call) {
	const std::string project = call.project();
	auto stmt = call.db().prepare("SELECT json_build_object('id', s.id, 'code', s.code, 'title', s.title, 'description', COALESCE(s.description, ''), 'status', s.status, "
		"'priority', s.priority, 'category', s.category, 'version', s.version, 'updated_at', " + iso_sql("s.updated_at") + ", 'preconditions', s.preconditions, 'postconditions', s.postconditions, "
		"'principles', " + kPrinciplesSql + ", 'acceptance', COALESCE((SELECT json_agg(json_build_object('id', a.id, 'text', a.text, 'level', a.level, 'kind', a.kind) ORDER BY a.ordinal, a.id) "
		"FROM spec_acceptance a WHERE a.spec_id = s.id AND a.enabled), '[]'::json), "
		"'targets', COALESCE((SELECT json_agg(json_build_object('kind', t.kind, 'name', COALESCE(CASE t.kind WHEN 'object' THEN (SELECT o.label FROM objects o WHERE o.id = t.ref_id) "
		"WHEN 'domain' THEN (SELECT d.name FROM domains d WHERE d.id = t.ref_id) WHEN 'layout' THEN (SELECT l.name FROM layouts l WHERE l.id = t.ref_id) "
		"WHEN 'project' THEN (SELECT r.name FROM projects r WHERE r.id = t.ref_id) END, t.ref_id)) ORDER BY t.id) FROM spec_targets t WHERE t.spec_id = s.id), '[]'::json))::text "
		"FROM specs s WHERE s.project_id = ? AND s.id = ? AND s.deleted_at IS NULL");
	stmt.bind_all(project, call.text("id"));
	auto spec = json_row(stmt);
	if (!spec) throw AppError::not_found("spec_not_found");
	//条件は文字の並びのほか、{text} の形でも入っている
	for (const char* name : { "preconditions", "postconditions" }) {
		Json lines = Json::array();
		for (const Json& one : (*spec)[name]) lines.push_back(one.is_string() ? one : one.is_object() && one.contains("text") ? one["text"] : Json(lapilli::json::stringify(one)));
		(*spec)[name] = std::move(lines);
	}
	(*spec)["mark"] = mark_of((*spec)["principles"]);
	auto choices = call.db().prepare("SELECT json_build_object('id', p.id, 'label', p.code || ' ' || p.title)::text FROM spec_principles p WHERE p.project_id = ? AND p.state = 'adopted' ORDER BY p.code");
	choices.bind_all(project);
	return Json{ { "project", project_head(call.db(), project) }, { "spec", std::move(*spec) }, { "choices", json_rows(choices) }, { "can_edit", call.can_edit() } };
}

Json list_fragments(Call& call) {
	const std::string project = call.project();
	auto sums = call.db().prepare("SELECT json_build_object('pending', count(*) FILTER (WHERE r.fragment_id IS NULL), 'integrated', count(*) FILTER (WHERE r.disposition <> 'rejected'), "
		"'rejected', count(*) FILTER (WHERE r.disposition = 'rejected'))::text FROM spec_fragments f LEFT JOIN spec_reconstruction_fragments r ON r.fragment_id = f.id WHERE f.project_id = ?");
	sums.bind_all(project);
	auto stmt = call.db().prepare("SELECT json_build_object('id', f.id, 'content', f.content, 'source', f.source, 'created_at', " + iso_sql("f.created_at") + ", 'implementation', f.implementation_state, "
		"'state', CASE WHEN r.fragment_id IS NULL THEN 'pending' WHEN r.disposition = 'rejected' THEN 'rejected' ELSE 'integrated' END, 'reason', r.reason, 'version', c.confirmed_version)::text "
		"FROM spec_fragments f LEFT JOIN spec_reconstruction_fragments r ON r.fragment_id = f.id LEFT JOIN spec_reconstructions c ON c.id = r.reconstruction_id "
		"WHERE f.project_id = ? ORDER BY (r.fragment_id IS NULL) DESC, f.created_at DESC, f.id DESC LIMIT ?");
	stmt.bind_all(project, kMaxFragments);
	return Json{ { "project", project_head(call.db(), project) }, { "counts", json_row(sums).value_or(Json::object()) }, { "fragments", json_rows(stmt) } };
}

Json follow(Call& call) {
	const std::string project = call.project(true), spec = call.text("spec"), principle = call.text("principle");
	routes::in_transaction(call.db(), [&] {
		//いま見ている版を、判断の時の版として残す
		auto now = call.db().prepare("SELECT s.version, p.revision, p.state FROM specs s, spec_principles p WHERE s.id = ? AND s.project_id = ? AND s.deleted_at IS NULL AND p.id = ? AND p.project_id = s.project_id FOR UPDATE");
		now.bind_all(spec, project, principle);
		const auto seen = now.first([](const db::Row& row) { return std::tuple(row.int64(0), row.int64(1), std::string(row.text(2))); });
		if (!seen) throw AppError::not_found("spec_or_principle_not_found");
		if (std::get<2>(*seen) != "adopted") throw AppError::conflict("principle_not_adopted");
		auto stmt = call.db().prepare("INSERT INTO spec_principle_follows(spec_id, principle_id, stance, note, spec_version, principle_revision, decided_by) VALUES(?, ?, ?, ?, ?, ?, ?) "
			"ON CONFLICT (spec_id, principle_id) DO UPDATE SET stance = EXCLUDED.stance, note = EXCLUDED.note, spec_version = EXCLUDED.spec_version, principle_revision = EXCLUDED.principle_revision, "
			"decided_by = EXCLUDED.decided_by, decided_at = now()");
		stmt.bind_all(spec, principle, call.text("stance"), call.text("note"), std::get<0>(*seen), std::get<1>(*seen), http::current_identity().user_id);
		stmt.run();
	});
	http::record_audit(call.db(), { .project_id = project, .action = "spec.principle.link", .target_kind = "spec", .target_id = spec, .meta = Json{ { "principle", principle }, { "stance", call.text("stance") } } });
	return Json{ { "linked", true } };
}

Json unfollow(Call& call) {
	const std::string project = call.project(true), spec = call.text("spec"), principle = call.text("principle");
	if (!routes::in_project(call.db(), "specs", project, spec)) throw AppError::not_found("spec_not_found");
	auto stmt = call.db().prepare("DELETE FROM spec_principle_follows WHERE spec_id = ? AND principle_id = ?");
	stmt.bind_all(spec, principle);
	stmt.run();
	http::record_audit(call.db(), { .project_id = project, .action = "spec.principle.unlink", .target_kind = "spec", .target_id = spec, .meta = Json{ { "principle", principle } } });
	return Json{ { "linked", false } };
}

}

std::vector<ScreenOperation> spec_operations() {
	const Json head = { { "id", "text" }, { "name", "text" } };
	const Json stage = { { "id", "text" }, { "ordinal", "integer" }, { "name", "text" }, { "emotion", "text" }, { "valence", "integer" } };
	const Json lines = Json::array({ "text" });
	const auto op = [](std::string name, Level level, std::string about, Json input, Json output, std::function<Json(Call&)> run) {
		return ScreenOperation{ .name = std::move(name), .level = level, .about = std::move(about), .input = std::move(input), .output = std::move(output), .run = std::move(run), .input_schema = {}, .output_schema = {} };
	};
	return {
		op("specs.list", Level::read, "体系の仕様と、原則への印。mark は follows (従う)、none (原則なし)、conflicts (食い違い)、stale (仕様か原則が後で変わった)", { { "project?", "text:40" } },
			{ { "project", head }, { "version", "text?" }, { "counts", { { "all", "integer" }, { "follows", "integer" }, { "stale", "integer" }, { "conflicts", "integer" }, { "none", "integer" } } },
				{ "specs", Json::array({ { { "id", "text" }, { "code", "text" }, { "title", "text" }, { "status", "=draft|review|approved|obsolete" }, { "priority", "=must|should|could|wont" },
					{ "category", "=behavior|appearance|data|interaction" }, { "version", "integer" }, { "updated_at", "iso" }, { "mark", "=follows|none|conflicts|stale" },
					{ "principles", Json::array({ { { "id", "text" }, { "code", "text" }, { "title", "text" }, { "stance", "=follows|conflicts" }, { "stale", "flag" } } }) } } }) } }, list_specs),
		op("specs.show", Level::read, "仕様 1 件と、従う原則、その根拠の場面", { { "project?", "text:40" }, { "id", "text:40" } },
			{ { "project", head }, { "spec", { { "id", "text" }, { "code", "text" }, { "title", "text" }, { "description", "text" }, { "status", "=draft|review|approved|obsolete" },
				{ "priority", "=must|should|could|wont" }, { "category", "=behavior|appearance|data|interaction" }, { "version", "integer" }, { "updated_at", "iso" }, { "mark", "=follows|none|conflicts|stale" },
				{ "preconditions", lines }, { "postconditions", lines }, { "acceptance", Json::array({ { { "id", "text" }, { "text", "text" }, { "level", "text" }, { "kind", "text" } } }) },
				{ "targets", Json::array({ { { "kind", "text" }, { "name", "text" } } }) },
				{ "principles", Json::array({ { { "id", "text" }, { "code", "text" }, { "title", "text" }, { "statement", "text" }, { "state", "text" }, { "stance", "=follows|conflicts" }, { "note", "text" },
					{ "decided_by", "text" }, { "decided_at", "iso" }, { "stale", "flag" }, { "stages", Json::array({ stage }) } } }) } } },
				{ "choices", Json::array({ { { "id", "text" }, { "label", "text" } } }) }, { "can_edit", "flag" } }, show_spec),
		op("specs.follow", Level::write, "仕様と採用済みの原則の関係を決める。stance は follows (従う) か conflicts (食い違う)", { { "project?", "text:40" }, { "spec", "text:40" }, { "principle", "text:40" },
			{ "stance", "=follows|conflicts" }, { "note?", "text:1000" } }, { { "linked", "flag" } }, follow),
		op("specs.unfollow", Level::write, "仕様と原則の関係を外す", { { "project?", "text:40" }, { "spec", "text:40" }, { "principle", "text:40" } }, { { "linked", "flag" } }, unfollow),
		op("fragments.list", Level::read, "仕様の断片。まだ体系に入れていない物から", { { "project?", "text:40" } },
			{ { "project", head }, { "counts", { { "pending", "integer" }, { "integrated", "integer" }, { "rejected", "integer" } } },
				{ "fragments", Json::array({ { { "id", "text" }, { "content", "text" }, { "source", "text" }, { "created_at", "iso" }, { "implementation", "=unverified|unimplemented|implemented" },
					{ "state", "=pending|integrated|rejected" }, { "reason", "text?" }, { "version", "text?" } } }) } }, list_fragments),
	};
}

}
