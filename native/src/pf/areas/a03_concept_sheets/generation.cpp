// Domain: concept-sheet
#include "pf/areas/a03_concept_sheets/generation.hpp"

#include "pf/areas/a03_concept_sheets/js_value.hpp"
#include "pf/areas/a03_concept_sheets/store.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"

namespace pf::concept_sheets {

using http::AppError;

const auth::Identity& auto_update_actor() {
	static const auth::Identity actor{ "system:concept-sheet-auto-update", "system", "自動更新", std::nullopt };
	return actor;
}

GenerationPlan plan_from_latest(db::Connection& db, const std::string& project_id, const std::string& sheet_id, const std::string& kind,
	const std::string& instructions, const auth::Identity& actor, std::optional<std::int64_t> expected_revision) {
	const auto head = find_sheet_row(db, project_id, sheet_id);
	if (!head) throw AppError::not_found("concept_sheet_not_found");
	const auto revision = head->at("revision").get<std::int64_t>();
	if (expected_revision && revision != *expected_revision) throw AppError::conflict("concept_sheet_revision_conflict");
	GenerationPlan plan;
	plan.material = read_material(db, project_id);
	assert_material_present(plan.material);
	const Json& payload = head->at("payload");
	plan.candidates = resolve_base_candidates(db, project_id, payload, actor.user_id);
	plan.project_id = project_id;
	plan.sheet_id = sheet_id;
	plan.expected_revision = revision;
	plan.kind = kind;
	plan.instructions = instructions;
	plan.previous = payload.at("design");
	plan.actor = actor;
	return plan;
}

void run_generation(const http::AppContext& app, const GenerationPlan& plan, const AstraRunner& run) {
	const Material& material = plan.material;
	Written written = write_sheet(*app.repo_root, run,
		{ material, plan.candidates, plan.instructions, plan.previous, plan.kind == "auto" });
	auto lease = http::open_db(app);
	db::Connection& db = *lease;
	Material current = read_material(db, plan.project_id);
	//UX (キャッチコピー・制約を含む) が生成中に変わったら保存しない。仕様・ビジュアルの変化は保存し、紙面は「古い」になる
	if (current.digest != material.digest) throw AppError::conflict("concept_sheet_source_changed");
	const bool filled = material.catchcopy.empty();
	if (filled) {
		//空欄だけを AI の案で埋める。人が生成中に書いていたら、その文言を優先してこのシートは保存しない
		if (!fill_empty_catchcopy(db, plan.project_id, written.design.at("catchcopy").get<std::string>(), material.revision))
			throw AppError::conflict("concept_sheet_source_changed");
		current = read_material(db, plan.project_id);
	}
	VersionWrite write{ plan.sheet_id, plan.project_id, plan.expected_revision, plan.kind, plan.actor.user_id, written.design, Json::object(), Json::array() };
	std::vector<std::pair<std::string, std::string>> labels;
	for (const SceneCandidate& c : plan.candidates) {
		labels.emplace_back(c.image.label, c.image.digest);
		write.visual_refs.push_back(c.ref);
	}
	//仕様の digest は、Astra に渡した (生成を始めたときの) ものを残す
	write.source["uxGoalRevision"] = current.revision;
	write.source["uxDigest"] = current.digest;
	write.source["specDigest"] = material.spec_digest;
	write.source["imagesDigest"] = images_digest(labels);
	write.source["skillDigest"] = written.skill_digest;
	write.source["model"] = written.model;
	write.source["instructions"] = plan.instructions;
	const SavedVersion saved = persist_version(db, write);
	Json meta = Json::object();
	meta["revision"] = saved.revision;
	meta["rv"] = saved.rv;
	meta["kind"] = plan.kind;
	meta["uxGoalRevision"] = current.revision;
	meta["images"] = plan.candidates.size();
	meta["model"] = written.model;
	meta["catchcopyFilled"] = filled;
	const auth::IdentityScope identity(plan.actor);
	http::record_audit(db, { plan.project_id, plan.kind == "auto" ? "concept_sheet.auto_update" : "concept_sheet.generate", "concept_sheet", plan.sheet_id, meta });
}

}
