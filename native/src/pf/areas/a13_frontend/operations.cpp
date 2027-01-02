// Domain: declared-frontend
#include "pf/areas/a13_frontend/operations.hpp"

#include <algorithm>

#include "pf/areas/a13_frontend/shapes.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"

namespace pf::frontend {

namespace {
//UX と原則を書ける役割 (ux_design のルートと同じ)
const std::vector<std::string> kEditors = { "owner", "planner", "designer" };
}

std::string_view level_name(Level level) {
	switch (level) {
	case Level::read: return "read";
	case Level::write: return "write";
	case Level::human: return "human";
	}
	return "human";
}

db::Connection& Call::db() {
	if (!lease_) lease_.emplace(http::open_db(app));
	return **lease_;
}

std::string Call::text(const char* name) const {
	const auto it = input.find(name);
	return it == input.end() || !it->is_string() ? std::string() : it->get<std::string>();
}

std::string Call::project(bool edit) {
	std::string id = text("project");
	if (id.empty()) {
		const auto& who = http::current_identity();
		auto stmt = db().prepare(who.service ? "SELECT id FROM projects WHERE deleted_at IS NULL ORDER BY updated_at DESC, id LIMIT 1"
			: "SELECT p.id FROM projects p JOIN project_members m ON m.project_id = p.id WHERE p.deleted_at IS NULL AND m.user_id = ? ORDER BY p.updated_at DESC, p.id LIMIT 1");
		if (!who.service) stmt.bind_all(who.user_id);
		id = stmt.first([](const db::Row& row) { return std::string(row.text(0)); }).value_or("");
		if (id.empty()) throw http::AppError::not_found("no_project");
	} else {
		auto stmt = db().prepare("SELECT 1 FROM projects WHERE id = ? AND deleted_at IS NULL");
		stmt.bind_all(id);
		if (!stmt.first([](const db::Row&) { return true; })) throw http::AppError::not_found("project_not_found");
	}
	role_ = http::require_role(db(), id, edit ? kEditors : http::all_roles());
	return id;
}

bool Call::can_edit() { return std::ranges::find(kEditors, role_) != kEditors.end(); }

const std::vector<ScreenOperation>& screen_operations() {
	static const std::vector<ScreenOperation> operations = [] {
		std::vector<ScreenOperation> all;
		for (auto part : { ux_operations(), spec_operations(), scene_operations(), talk_operations(), revision_operations() }) std::ranges::move(part, std::back_inserter(all));
		for (ScreenOperation& one : all) {
			one.input_schema = expand_input(one.input, one.name);
			one.output_schema = expand_shape(one.output, one.name);
		}
		return all;
	}();
	return operations;
}

const ScreenOperation* find_operation(std::string_view name) {
	const auto& all = screen_operations();
	const auto it = std::ranges::find(all, name, &ScreenOperation::name);
	return it == all.end() ? nullptr : &*it;
}

Json operations_document() {
	Json operations = Json::object();
	for (const ScreenOperation& one : screen_operations()) {
		operations[one.name] = Json{ { "level", level_name(one.level) }, { "about", one.about }, { "input", one.input_schema }, { "output", one.output_schema } };
	}
	return Json{ { "format", "ludiars-ui/1" }, { "kind", "operations" }, { "name", kService }, { "contract", kContract }, { "operations", std::move(operations) } };
}

Json json_rows(db::Statement& stmt) {
	Json out = Json::array();
	stmt.for_each([&](const db::Row& row) { out.push_back(Json::parse(row.text(0))); });
	return out;
}

std::optional<Json> json_row(db::Statement& stmt) {
	return stmt.first([](const db::Row& row) { return Json::parse(row.text(0)); });
}

Json project_head(db::Connection& db, const std::string& project) {
	auto stmt = db.prepare("SELECT json_build_object('id', id, 'name', name)::text FROM projects WHERE id = ?");
	stmt.bind_all(project);
	return json_row(stmt).value_or(Json::object());
}

std::string iso_sql(const std::string& column) { return "to_char(" + column + " AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS.MS\"Z\"')"; }

}
