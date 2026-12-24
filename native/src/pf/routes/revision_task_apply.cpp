// Domain: live-review
#include "pf/routes/revision_task_apply.hpp"

#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/live_review/layout.hpp"
#include "pf/routes/revision_task_store.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/routes/scene_editor.hpp"

namespace pf::routes::revision_tasks {

using lapilli::Json;
using http::AppError;

namespace {

const Json* find_by_id(const Json& list, const std::string& id, const char* key = "id") {
	if (!list.is_array()) return nullptr;
	for (const Json& item : list) {
		const auto it = item.is_object() ? item.find(key) : item.end();
		if (item.is_object() && it != item.end() && it->is_string() && it->get_ref<const std::string&>() == id) return &item;
	}
	return nullptr;
}

//shot.scene?.layoutId (空文字は無いのと同じ)
std::optional<std::string> shot_layout_id(const Json& shot) {
	const auto scene = shot.find("scene");
	if (scene == shot.end() || !scene->is_object()) return std::nullopt;
	const auto id = scene->find("layoutId");
	if (id == scene->end() || !id->is_string() || id->get_ref<const std::string&>().empty()) return std::nullopt;
	return id->get<std::string>();
}

//JS のオブジェクトのキーの順: 配列の添字になるキー ("0"〜"4294967294" の正準形) を数の昇順で先に、残りは足した順
bool index_key(const std::string& key, unsigned long long& value) {
	if (key.empty() || key.size() > 10 || (key.size() > 1 && key[0] == '0')) return false;
	value = 0;
	for (const char c : key) {
		if (c < '0' || c > '9') return false;
		value = value * 10 + static_cast<unsigned long long>(c - '0');
	}
	return value <= 4294967294ULL;
}

Json js_key_order(const std::vector<std::pair<std::string, Json>>& entries) {
	std::map<unsigned long long, const std::pair<std::string, Json>*> indexed;
	std::vector<const std::pair<std::string, Json>*> named;
	for (const auto& entry : entries) {
		unsigned long long value = 0;
		if (index_key(entry.first, value)) indexed[value] = &entry;
		else named.push_back(&entry);
	}
	Json out = Json::object();
	for (const auto& [value, entry] : indexed) out[entry->first] = entry->second;
	for (const auto* entry : named) out[entry->first] = entry->second;
	return out;
}

Json not_linked(const char* reason) { return Json{ { "linked", false }, { "reason", reason } }; }


}

ApplyOutcome apply_layout_to_scene(db::Connection& db, const std::string& pid, const std::string& tid, const std::string& aid,
	const ApplyRequest& request, const std::string& actor) {
	const auto payload = read_payload(db, pid, tid);
	if (!payload) throw AppError::not_found("revision_task_not_found");
	//findLayoutAnnotation
	const Json* item = find_by_id(payload->at("annotations"), aid);
	if (!item) throw AppError::not_found("revision_annotation_not_found");
	if (item->at("kind") != "layout") throw AppError::bad_request("revision_annotation_not_layout");
	const Json* shot = find_by_id(payload->at("shots"), item->at("shotId").get<std::string>());
	if (!shot) throw AppError::not_found("revision_annotation_not_found");
	const auto layout_id = shot_layout_id(*shot);
	if (!layout_id) throw AppError::conflict("revision_layout_not_linked");
	//レイヤーの参照はトランザクションの前に読んで確かめる (動かしてもレイヤーは変わらず、中で revision を確かめる)
	if (const auto before = read_stored_scene(db, pid, *layout_id); before && before->revision == request.expected_scene_revision) {
		const auto layers = before->document.find("layers");
		assert_scene_layer_references(db, pid, *layout_id, layers == before->document.end() ? Json::array() : *layers);
	}

	const std::string now = http::now_timestamp();
	ApplyOutcome outcome;
	outcome.layout_id = *layout_id;
	in_transaction(db, [&] {
		//(1) タスクの行をロックして revision と記録を確かめる
		auto lock = db.prepare("SELECT revision,layout_applied FROM spec_revision_tasks WHERE project_id=? AND id=? FOR UPDATE");
		lock.bind_all(pid, tid);
		const auto row = lock.first([](const db::Row& r) {
			return std::make_pair(std::stod(std::string(r.text(0))), live_review::parse_layout_applied(r.is_null(1) ? std::string_view() : r.text(1)));
		});
		if (!row) throw AppError::not_found("revision_task_not_found");
		if (row->first != request.expected_revision) throw AppError::conflict("revision_task_revision_conflict");
		const Json& record = row->second;
		if (find_by_id(record, aid, "annotationId")) throw AppError::conflict("revision_layout_already_applied");
		//(2) シーンをロックして revision と結び付きを確かめ、動かした文書を保存の検査に通す
		const auto scene = read_stored_scene(db, pid, *layout_id, true);
		if (scene && scene->revision != request.expected_scene_revision) throw AppError::conflict("scene_revision_conflict");
		live_review::LayoutPlan plan = live_review::plan_layout_apply(*shot, *item, scene ? &*scene : nullptr);
		if (!plan.ok) {
			if (plan.reason == "invalid_scene") throw AppError::bad_request("invalid_scene", plan.detail);
			throw AppError::conflict(plan.reason);
		}
		//(3) シーンを書く (保存と同じ compare-and-swap)
		if (!persist_scene(db, *layout_id, pid, plan.document, request.expected_scene_revision, now)) throw AppError::conflict("scene_revision_conflict");
		const double scene_revision = request.expected_scene_revision + 1;
		//(4) layout_applied を記録する
		const Json entry{ { "annotationId", aid }, { "sceneRevision", scene_revision }, { "appliedAt", now }, { "appliedBy", actor } };
		const auto next = live_review::record_layout_applied(record, entry);
		if (!next) throw AppError::conflict("revision_layout_already_applied");
		auto update = db.prepare("UPDATE spec_revision_tasks SET layout_applied=?,revision=revision+1,updated_by=?,updated_at=? "
			"WHERE project_id=? AND id=? AND revision=? RETURNING id");
		update.bind_all(lapilli::json::stringify(*next), actor, now, pid, tid, request.expected_revision);
		if (!update.first([](const db::Row&) { return true; })) throw AppError::conflict("revision_task_revision_conflict");
		outcome.document = std::move(plan.document);
		outcome.element_id = plan.element_id;
		outcome.scene_revision = scene_revision;
	});
	auto task = read_task(db, pid, tid);
	if (!task) throw AppError::not_found("revision_task_not_found");
	outcome.task = std::move(*task);
	return outcome;
}

Json describe_layout_links(db::Connection& db, const std::string& pid, const Json& task, const Json& payload) {
	std::vector<std::pair<std::string, Json>> links;
	std::map<std::string, std::optional<live_review::StoredScene>> scenes;
	std::set<std::string> applied;
	for (const Json& entry : task.at("layoutApplied")) applied.insert(entry.at("annotationId").get<std::string>());
	for (const Json& item : payload.at("annotations")) {
		if (item.at("kind") != "layout") continue;
		const std::string id = item.at("id").get<std::string>();
		if (applied.contains(id)) {
			links.emplace_back(id, not_linked("revision_layout_already_applied"));
			continue;
		}
		const Json* shot = find_by_id(payload.at("shots"), item.at("shotId").get<std::string>());
		const auto layout_id = shot ? shot_layout_id(*shot) : std::nullopt;
		if (!shot || !layout_id) {
			links.emplace_back(id, not_linked("revision_layout_not_linked"));
			continue;
		}
		if (!scenes.contains(*layout_id)) scenes[*layout_id] = read_stored_scene(db, pid, *layout_id);
		const auto& scene = scenes.at(*layout_id);
		const live_review::LayoutLink link = live_review::find_layout_link(*shot, item, scene ? &*scene : nullptr);
		if (link.ok && scene) {
			links.emplace_back(id, Json{ { "linked", true }, { "layoutId", *layout_id }, { "frameId", link.frame->at("id") },
				{ "elementId", link.element->at("id") }, { "sceneRevision", scene->revision } });
		} else {
			links.emplace_back(id, not_linked(link.ok ? "revision_layout_not_linked" : link.reason.c_str()));
		}
	}
	//同じ id は後の値で最初の位置 (JS の links[id] = …)
	std::vector<std::pair<std::string, Json>> unique;
	for (auto& [key, value] : links) {
		bool replaced = false;
		for (auto& existing : unique)
			if (existing.first == key) {
				existing.second = value;
				replaced = true;
			}
		if (!replaced) unique.emplace_back(key, value);
	}
	return js_key_order(unique);
}

}
