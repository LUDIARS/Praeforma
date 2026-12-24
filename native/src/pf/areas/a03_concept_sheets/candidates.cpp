// Domain: concept-sheet
#include "pf/areas/a03_concept_sheets/candidates.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "lapilli/text.hpp"
#include "pf/areas/a03_concept_sheets/js_value.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/generation.hpp"
#include "pf/routes/image_data.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/text/collate.hpp"

namespace pf::concept_sheets {

using db::Connection;
using http::AppError;

namespace {

constexpr int kVisualsPerProject = 30, kVisualLabelMax = 60;

//申告された種類と中身の先頭が一致するか
bool matches_signature(const std::string& mime, const std::string& b) {
	const auto starts = [&](std::string_view head, std::size_t at = 0) { return b.size() >= at + head.size() && std::string_view(b).substr(at, head.size()) == head; };
	if (mime == "image/png") return starts("\x89PNG");
	if (mime == "image/jpeg") return starts("\xff\xd8\xff");
	return starts("RIFF") && starts("WEBP", 8);
}

//保存済みの画像も、入力と同じ確認を通してから使う
std::vector<SceneCandidate> to_candidates(const std::vector<Json>& rows) {
	std::vector<SceneCandidate> out;
	std::size_t total = 0;
	for (const Json& r : rows) {
		SceneCandidate c;
		c.image = decode_scene_image(r.at("label").get<std::string>(), r.at("dataUrl").get_ref<const std::string&>());
		total += c.image.bytes.size();
		c.ref = Json{ { "visualId", r.at("id") }, { "digest", r.at("digest") }, { "kind", r.at("kind") }, { "label", r.at("label") }, { "note", r.at("note") } };
		c.featured = r.at("featured").get<bool>();
		out.push_back(std::move(c));
	}
	//1 枚ずつの問題が先。合計は全部を読んでから見る
	if (total > kSceneImagesTotalMaxBytes) throw AppError("scene_images_too_large", 413);
	return out;
}

//ids の順に、削除していない行を並べる。見つからないものは落とす
std::vector<Json> in_order(Connection& db, const std::string& project_id, const std::vector<std::string>& ids) {
	std::map<std::string, Json> by_id;
	for (Json& row : find_visuals(db, project_id, ids)) by_id.emplace(row.at("id").get<std::string>(), std::move(row));
	std::vector<Json> out;
	for (const std::string& id : ids) {
		const auto it = by_id.find(id);
		if (it != by_id.end()) out.push_back(it->second);
	}
	return out;
}

std::vector<Json> list_visuals(Connection& db, const std::string& project_id) {
	//画像の中身は読まない
	static const db::Table meta{ "project_visuals", {
		{ "id", "id", db::ColumnKind::text },
		{ "kind", "kind", db::ColumnKind::text },
		{ "featured", "featured", db::ColumnKind::boolean },
		{ "createdAt", "created_at", db::ColumnKind::timestamptz },
	} };
	auto stmt = db.prepare(db::select_from(meta) + " WHERE (\"project_id\" = ? AND \"deleted_at\" IS NULL) ORDER BY \"created_at\" asc, \"id\" asc");
	stmt.bind_all(project_id);
	std::vector<Json> rows;
	stmt.for_each([&](const db::Row& row) { rows.push_back(db::read_row(row, meta)); });
	return rows;
}

//insertProjectVisual (db/project-visual-persistence.ts)
void insert_visual(Connection& db, const std::string& id, const std::string& project_id, const SceneImage& image, const std::string& data_url, const std::string& created_by) {
	const std::string now = http::now_timestamp();
	bool inserted = false;
	routes::in_transaction(db, [&] {
		auto insert = db.prepare("INSERT INTO project_visuals(id,project_id,kind,label,note,featured,mime_type,byte_size,digest,data_url,revision,created_by,created_at,updated_at) "
			"SELECT ?::text,p.id,'screenshot',?::text,'',false,?::text,?::integer,?::text,?::text,1,?::text,?::timestamptz,?::timestamptz "
			"FROM projects p WHERE p.id=? AND p.deleted_at IS NULL "
			"AND (SELECT count(*) FROM project_visuals WHERE project_id=? AND deleted_at IS NULL) < ? RETURNING id");
		insert.bind_all(id, lapilli::text::js_slice(image.label, 0, kVisualLabelMax), image.mime_type, image.bytes.size(), image.digest, data_url,
			created_by, now, now, project_id, project_id, kVisualsPerProject);
		insert.for_each([&](const db::Row&) { inserted = true; });
	});
	if (inserted) return;
	routes::require_live_project(db, project_id);
	throw AppError("visual_limit_reached", 422, Json{ { "max", kVisualsPerProject } });
}

//前の形の行が持つ画像をビジュアル (スクリーンショット) へ移す。同じ画像が登録済みならそれを使う
std::vector<std::string> import_legacy_images(Connection& db, const std::string& project_id, const Json& images, const std::string& created_by) {
	std::vector<std::string> ids;
	for (const Json& legacy : images) {
		const Json* data_url = prop(legacy, "dataUrl");
		if (!data_url || !data_url->is_string()) throw AppError::bad_request("invalid_scene_image");
		const std::string& url = data_url->get_ref<const std::string&>();
		const SceneImage image = decode_scene_image(text_of(prop(legacy, "label"), "label"), url);
		auto find = db.prepare("SELECT \"id\" FROM \"project_visuals\" WHERE (\"project_id\" = ? AND \"digest\" = ? AND \"deleted_at\" IS NULL) "
			"ORDER BY \"created_at\" asc LIMIT ?");
		find.bind_all(project_id, image.digest, 1);
		if (const auto existing = find.first([](const db::Row& row) { return std::string(row.text(0)); })) {
			ids.push_back(*existing);
			continue;
		}
		const std::string id = http::new_ulid();
		insert_visual(db, id, project_id, image, url, created_by);
		ids.push_back(id);
	}
	return ids;
}

}

SceneImage decode_scene_image(const std::string& label, const std::string& data_url) {
	auto image = routes::image_data(data_url);
	if (!image || image->bytes.empty()) throw AppError::bad_request("invalid_scene_image");
	if (image->bytes.size() > kSceneImageMaxBytes) throw AppError("scene_image_too_large", 413);
	if (!matches_signature(image->mime, image->bytes)) throw AppError::bad_request("invalid_scene_image");
	std::string digest = routes::generation::digest(image->bytes);
	return { label, std::move(image->mime), std::move(digest), std::move(image->bytes) };
}

std::string images_digest(const std::vector<std::pair<std::string, std::string>>& label_digests) {
	Json pairs = Json::array();
	for (const auto& [label, digest] : label_digests) pairs.push_back(Json::array({ label, digest }));
	return routes::generation::digest(lapilli::json::stringify(pairs));
}

std::vector<Json> find_visuals(Connection& db, const std::string& project_id, const std::vector<std::string>& ids, bool include_deleted) {
	std::vector<Json> rows;
	const std::set<std::string> unique(ids.begin(), ids.end());
	if (unique.empty()) return rows;
	std::string marks = "?";
	for (std::size_t i = 1; i < unique.size(); ++i) marks += ",?";
	auto stmt = db.prepare(db::select_from(db::project_visuals()) + " WHERE (\"project_id\" = ? AND \"id\" IN (" + marks + ")" +
		(include_deleted ? ")" : " AND \"deleted_at\" IS NULL)"));
	stmt.bind_all(project_id);
	int at = 2;
	for (const std::string& id : unique) stmt.bind_text(at++, id);
	stmt.for_each([&](const db::Row& row) { rows.push_back(db::read_row(row, db::project_visuals())); });
	return rows;
}

std::vector<SceneCandidate> resolve_selected_visuals(Connection& db, const std::string& project_id, const std::vector<std::string>& ids) {
	if (std::set<std::string>(ids.begin(), ids.end()).size() != ids.size()) throw AppError::bad_request("invalid_visual_selection");
	const auto rows = in_order(db, project_id, ids);
	if (rows.size() != ids.size()) throw AppError::bad_request("invalid_visual_selection");
	return to_candidates(rows);
}

std::vector<std::string> default_candidate_ids(std::vector<Json> visuals) {
	const auto text = [](const Json& v, const char* key) -> const std::string& { return v.at(key).get_ref<const std::string&>(); };
	std::stable_sort(visuals.begin(), visuals.end(), [&](const Json& a, const Json& b) {
		const int newest = text::js_locale_compare(text(b, "createdAt"), text(a, "createdAt"), text::Locale::en_US);
		return (newest ? newest : text::js_locale_compare(text(a, "id"), text(b, "id"), text::Locale::en_US)) < 0;
	});
	std::vector<std::string> picked;
	const auto pick = [&](auto&& wanted) {
		for (const Json& v : visuals) {
			if (picked.size() >= kSceneImagesMax) return;
			if (wanted(v) && std::find(picked.begin(), picked.end(), text(v, "id")) == picked.end()) picked.push_back(text(v, "id"));
		}
	};
	pick([](const Json& v) { return v.at("kind") == "key_visual"; });
	pick([](const Json& v) { return v.at("featured").get<bool>(); });
	pick([](const Json& v) { return v.at("kind") == "concept_art"; });
	return picked;
}

std::vector<SceneCandidate> resolve_base_candidates(Connection& db, const std::string& project_id, const Json& payload, const std::string& created_by) {
	const Json& refs = array_or_empty(prop(payload, "visualRefs"));
	const Json& images = array_or_empty(prop(payload, "images"));
	std::vector<std::string> ids;
	if (!refs.empty()) {
		for (const Json& ref : refs) {
			const Json* id = prop(ref, "visualId");
			if (id && id->is_string()) ids.push_back(id->get<std::string>());
		}
	} else if (!images.empty()) {
		ids = import_legacy_images(db, project_id, images, created_by);
	}
	auto rows = in_order(db, project_id, ids);
	if (rows.empty()) rows = in_order(db, project_id, default_candidate_ids(list_visuals(db, project_id)));
	if (rows.empty()) throw AppError("concept_sheet_visuals_required", 422);
	return to_candidates(rows);
}

}
