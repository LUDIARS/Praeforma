#pragma once
//Drizzle の SQLite スキーマ (server/src/db/sqlite-schema.ts) のうち、native が読む表の列定義
//  列の並びは Drizzle の定義順 (select() の結果オブジェクトのキー順になる)
#include <string>
#include <vector>

namespace pf::db {

//Drizzle の列の型。JSON への出し方が決まる
enum class ColumnKind {
	text,			//text()                 → 文字列 / null
	integer,		//integer() mode number  → 数値 / null
	timestamp_ms,	//integer() timestamp_ms → new Date(ms) を JSON にした ISO 文字列 / null
	boolean,		//integer() boolean      → true / false / null
	json,			//text() mode json       → JSON.parse した値 / null
};

struct Column {
	std::string key;	//JS のキー (camelCase)
	std::string name;	//SQL の列名
	ColumnKind kind;
};

struct Table {
	std::string name;
	std::vector<Column> columns;
};

const Table& projects();
const Table& project_members();
const Table& domains();
const Table& objects();
const Table& object_attrs();
const Table& layouts();
const Table& layout_objects();
const Table& transitions();
const Table& specs();
const Table& spec_targets();
const Table& spec_acceptance();

}
