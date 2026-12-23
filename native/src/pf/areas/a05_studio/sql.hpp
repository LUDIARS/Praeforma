#pragma once
//この範囲の SQL の部品
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "pf/db/pg.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"

namespace pf::studio {

using Values = std::vector<std::optional<std::string>>;

//仮: NUL を含む文字列は、Node 版では Postgres が拒んで 500 になる。db::Statement は NUL の手前で切って渡すので、ここで止める
//  (共有ファイルへの依頼に書いた。db/pg.cpp に入ったら消す)
inline db::Statement bound(db::Connection& db, const std::string& sql, const Values& values) {
	auto stmt = db.prepare(sql);
	int index = 1;
	for (const auto& value : values) {
		if (value && value->find('\0') != std::string::npos) throw std::runtime_error("invalid byte sequence for encoding \"UTF8\": 0x00");
		if (value) stmt.bind_text(index++, *value);
		else stmt.bind_null(index++);
	}
	return stmt;
}

inline void run(db::Connection& db, const std::string& sql, const Values& values) { bound(db, sql, values).run(); }

inline std::vector<lapilli::Json> select_rows(db::Connection& db, const db::Table& table, const std::string& rest, const Values& values) {
	std::vector<lapilli::Json> rows;
	bound(db, db::select_from(table) + " " + rest, values).for_each([&](const db::Row& row) { rows.push_back(db::read_row(row, table)); });
	return rows;
}

//select().from(table).where(...).limit(1)
inline std::optional<lapilli::Json> select_one(db::Connection& db, const db::Table& table, const std::string& where, const Values& values) {
	auto rows = select_rows(db, table, "WHERE " + where + " LIMIT 1", values);
	return rows.empty() ? std::nullopt : std::optional(std::move(rows.front()));
}

//row[key] の文字列。NULL は空
inline std::optional<std::string> text_of(const lapilli::Json& row, const char* key) {
	const auto& value = row.at(key);
	return value.is_null() ? std::nullopt : std::optional(value.get<std::string>());
}

}
