// Domain: reference-materials
#pragma once
//担当09 のルートが共有する DB の部品
#include <optional>
#include <string>
#include <utility>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/db/rows.hpp"

namespace pf::references {

using lapilli::Json;

//jsonb の列 (Drizzle の PgJsonb は JSON.stringify、null は NULL)
inline void bind_jsonb(db::Statement& stmt, int index, const Json& value) {
	if (value.is_null()) stmt.bind_null(index);
	else stmt.bind_text(index, lapilli::json::stringify(value));
}

//zod を通していない値も渡せる、node-postgres の prepareValue と同じ文字列化
void bind_prepared(db::Statement& stmt, int index, const Json& value);

//data[key] が無いか null なら fallback (JS の data.key ?? fallback)
inline Json value_or(const Json& data, const char* key, Json fallback) {
	const auto it = data.find(key);
	return it == data.end() || it->is_null() ? std::move(fallback) : *it;
}

//table から id で 1 行。無ければ空
inline std::optional<Json> select_by_id(db::Connection& db, const db::Table& table, const std::string& id) {
	auto stmt = db.prepare(db::select_from(table) + " WHERE \"id\" = ? LIMIT ?");
	stmt.bind_text(1, id);
	stmt.bind_int64(2, 1);
	return stmt.first([&](const db::Row& row) { return db::read_row(row, table); });
}

//{ [key]: row } (JSON.stringify は undefined のキーを落とすので、行が無ければ {})
inline Json wrapped(const char* key, std::optional<Json> row) {
	Json body = Json::object();
	if (row) body[key] = std::move(*row);
	return body;
}

}
