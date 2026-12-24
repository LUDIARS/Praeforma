// Domain: concept-sheet
#include "pf/areas/a03_concept_sheets/store.hpp"

#include <algorithm>
#include <map>

#include "pf/areas/a03_concept_sheets/js_value.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::concept_sheets {

using db::Connection;
using http::AppError;

namespace {

AppError revision_conflict() { return AppError::conflict("concept_sheet_revision_conflict"); }

std::size_t count_rows(db::Statement& stmt) {
	std::size_t n = 0;
	stmt.for_each([&](const db::Row&) { ++n; });
	return n;
}

std::vector<Json> read_all(db::Statement& stmt, const db::Table& table) {
	std::vector<Json> rows;
	stmt.for_each([&](const db::Row& row) { rows.push_back(db::read_row(row, table)); });
	return rows;
}

}

bool is_current_format(const Json& row) {
	const Json* html = maybe_prop(maybe_prop(prop(row, "payload"), "design"), "html");
	return html && html->is_string();
}

std::optional<Json> find_sheet_row(Connection& db, const std::string& project_id, const std::string& id) {
	auto stmt = db.prepare(db::select_from(db::concept_sheets()) + " WHERE (\"project_id\" = ? AND \"id\" = ?) LIMIT ?");
	stmt.bind_all(project_id, id, 1);
	auto row = stmt.first([](const db::Row& r) { return db::read_row(r, db::concept_sheets()); });
	return row && is_current_format(*row) ? row : std::nullopt;
}

std::vector<Json> list_sheet_rows(Connection& db, const std::string& project_id, double limit, double offset) {
	auto stmt = db.prepare(db::select_from(db::concept_sheets()) + " WHERE \"project_id\" = ? ORDER BY \"updated_at\" desc, \"id\" LIMIT ? OFFSET ?");
	stmt.bind_all(project_id);
	http::bind_number(stmt, 2, limit + 1);
	http::bind_number(stmt, 3, offset);
	return read_all(stmt, db::concept_sheets());
}

std::vector<Json> list_auto_update_sheet_rows(Connection& db, const std::optional<std::string>& project_id) {
	auto stmt = db.prepare(db::select_from(db::concept_sheets()) + (project_id ? " WHERE (\"project_id\" = ? AND \"auto_update\" = true)" : " WHERE \"auto_update\" = true") +
		" ORDER BY \"updated_at\" asc, \"id\" asc");
	if (project_id) stmt.bind_all(*project_id);
	auto rows = read_all(stmt, db::concept_sheets());
	std::erase_if(rows, [](const Json& row) { return !is_current_format(row); });
	return rows;
}

std::optional<Json> find_version_row(Connection& db, const std::string& sheet_id, double rv) {
	auto stmt = db.prepare(db::select_from(db::concept_sheet_versions()) + " WHERE (\"sheet_id\" = ? AND \"rv\" = ?) LIMIT ?");
	stmt.bind_all(sheet_id);
	http::bind_number(stmt, 2, rv);
	stmt.bind_int64(3, 1);
	auto row = stmt.first([](const db::Row& r) { return db::read_row(r, db::concept_sheet_versions()); });
	return row && is_current_format(*row) ? row : std::nullopt;
}

Json list_version_summaries(Connection& db, const std::string& sheet_id) {
	static const db::Table summary{ "concept_sheet_versions", {
		{ "rv", "rv", db::ColumnKind::integer },
		{ "kind", "kind", db::ColumnKind::text },
		{ "createdAt", "created_at", db::ColumnKind::timestamptz },
	} };
	auto stmt = db.prepare(db::select_from(summary) + " WHERE \"sheet_id\" = ? ORDER BY \"rv\" desc");
	stmt.bind_all(sheet_id);
	Json out = Json::array();
	stmt.for_each([&](const db::Row& row) { out.push_back(db::read_row(row, summary)); });
	return out;
}

SavedVersion persist_version(Connection& db, const VersionWrite& w) {
	const std::string now = http::now_timestamp();
	Json head = Json::object();
	head["design"] = w.design;
	head["source"] = w.source;
	Json version = head;
	head["visualRefs"] = w.visual_refs;
	SavedVersion saved;
	routes::in_transaction(db, [&] {
		//最新版の行を作る / 次の版へ進める。削除済みプロジェクトには書かない
		if (w.expected_revision == 0) {
			auto insert = db.prepare("INSERT INTO concept_sheets(id,project_id,payload,revision,updated_at,auto_update,latest_rv) "
				"SELECT ?::text,id,?::jsonb,1,?::timestamptz,true,1 FROM projects WHERE id=? AND deleted_at IS NULL ON CONFLICT(id) DO NOTHING RETURNING id");
			insert.bind_all(w.id, lapilli::json::stringify(head), now, w.project_id);
			if (count_rows(insert) != 1) throw revision_conflict();
		} else {
			auto update = db.prepare("UPDATE concept_sheets SET payload=?::jsonb,revision=revision+1,latest_rv=latest_rv+1,updated_at=? "
				"WHERE id=? AND project_id=? AND revision=? AND EXISTS(SELECT 1 FROM projects WHERE id=? AND deleted_at IS NULL) RETURNING id");
			update.bind_all(lapilli::json::stringify(head), now, w.id, w.project_id, w.expected_revision, w.project_id);
			if (count_rows(update) != 1) throw revision_conflict();
		}
		//版が指すビジュアルが残っていて、中身が生成に使ったものと同じか (削除の印が付いた行は画像が残るのでよい)
		if (!w.visual_refs.empty()) {
			std::vector<std::string> ids;
			for (const Json& ref : w.visual_refs) {
				const std::string& id = ref.at("visualId").get_ref<const std::string&>();
				if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
			}
			std::string marks = "?";
			for (std::size_t i = 1; i < ids.size(); ++i) marks += ",?";
			auto stmt = db.prepare("SELECT id, digest FROM project_visuals WHERE project_id=? AND id IN (" + marks + ")");
			stmt.bind_all(w.project_id);
			for (std::size_t i = 0; i < ids.size(); ++i) stmt.bind_text(static_cast<int>(i) + 2, ids[i]);
			std::map<std::string, std::string> digests;
			stmt.for_each([&](const db::Row& row) { digests[std::string(row.text(0))] = std::string(row.text(1)); });
			for (const Json& ref : w.visual_refs) {
				const auto it = digests.find(ref.at("visualId").get_ref<const std::string&>());
				if (it == digests.end() || ref.at("digest") != it->second) throw AppError::conflict("concept_sheet_visual_removed");
			}
		}
		auto add = db.prepare("INSERT INTO concept_sheet_versions(sheet_id,rv,project_id,payload,visual_refs,kind,created_by,created_at) "
			"SELECT id,latest_rv,project_id,?::jsonb,?::jsonb,?::text,?::text,?::timestamptz FROM concept_sheets WHERE id=? AND project_id=? RETURNING sheet_id");
		add.bind_all(lapilli::json::stringify(version), lapilli::json::stringify(w.visual_refs), w.kind, w.created_by, now, w.id, w.project_id);
		if (count_rows(add) != 1) throw revision_conflict();
		auto read = db.prepare("SELECT revision, latest_rv FROM concept_sheets WHERE id=? AND project_id=?");
		read.bind_all(w.id, w.project_id);
		read.for_each([&](const db::Row& row) {
			saved = { std::stoll(std::string(row.text(0))), std::stoll(std::string(row.text(1))) };
		});
	});
	return saved;
}

void delete_sheet(Connection& db, const std::string& id, const std::string& project_id, double expected) {
	routes::in_transaction(db, [&] {
		auto head = db.prepare("DELETE FROM concept_sheets WHERE id=? AND project_id=? AND revision=? RETURNING id");
		head.bind_all(id, project_id);
		http::bind_number(head, 3, expected);
		if (count_rows(head) != 1) throw revision_conflict();
		auto versions = db.prepare("DELETE FROM concept_sheet_versions WHERE sheet_id=? AND project_id=?");
		versions.bind_all(id, project_id);
		versions.run();
	});
	//どの版も使わなくなった、削除済みの印のビジュアルを片付ける (purgeUnreferencedVisuals。別の取引)
	auto purge = db.prepare("DELETE FROM project_visuals WHERE project_id=? AND deleted_at IS NOT NULL AND NOT EXISTS ("
		"SELECT 1 FROM concept_sheet_versions v, jsonb_array_elements(v.visual_refs) r "
		"WHERE v.project_id = project_visuals.project_id AND r->>'visualId' = project_visuals.id)");
	purge.bind_all(project_id);
	purge.run();
}

void set_auto_update(Connection& db, const std::string& id, const std::string& project_id, bool enabled) {
	auto stmt = db.prepare("UPDATE \"concept_sheets\" SET \"auto_update\" = ? WHERE (\"id\" = ? AND \"project_id\" = ?) RETURNING \"id\"");
	stmt.bind_all(enabled, id, project_id);
	if (count_rows(stmt) != 1) throw AppError::not_found("concept_sheet_not_found");
}

bool fill_empty_catchcopy(Connection& db, const std::string& project_id, const std::string& text, std::int64_t expected_revision) {
	auto stmt = db.prepare("UPDATE \"projects\" SET \"ux_catchcopy\" = ?, \"ux_catchcopy_origin\" = 'ai', \"ux_goal_revision\" = ?, \"updated_at\" = ? "
		"WHERE (\"id\" = ? AND \"deleted_at\" IS NULL AND \"ux_catchcopy\" = '' AND \"ux_goal_revision\" = ?) RETURNING \"id\"");
	stmt.bind_all(text, expected_revision + 1, http::now_timestamp(), project_id, expected_revision);
	return count_rows(stmt) == 1;
}

}
