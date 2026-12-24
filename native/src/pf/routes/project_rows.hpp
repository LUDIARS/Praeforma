// Domain: spec-authoring
#pragma once
#include "pf/db/rows.hpp"

namespace pf::routes {

//Drizzle の select().where(...) と同じ列・行順で読む。
inline lapilli::Json project_rows(db::Connection& db, const db::Table& table, const std::string& pid,
                                 const std::string& where = "project_id = ?") {
	auto stmt = db.prepare(db::select_from(table) + " WHERE " + where);
	stmt.bind_all(pid);
	auto rows = lapilli::Json::array();
	stmt.for_each([&](const db::Row& row) { rows.push_back(db::read_row(row, table)); });
	return rows;
}

inline lapilli::Json related_rows(db::Connection& db, const db::Table& table, const std::string& column,
                                 const lapilli::Json& parents, const std::string& suffix = "") {
	if (parents.empty()) return lapilli::Json::array();
	std::string params = "?";
	for (std::size_t i = 1; i < parents.size(); ++i) params += ",?";
	auto stmt = db.prepare(db::select_from(table) + " WHERE " + column + " IN (" + params + ")" + suffix);
	int index = 1;
	for (const auto& p : parents) stmt.bind_text(index++, p.at("id").get<std::string>());
	auto rows = lapilli::Json::array();
	stmt.for_each([&](const db::Row& row) { rows.push_back(db::read_row(row, table)); });
	return rows;
}

}
