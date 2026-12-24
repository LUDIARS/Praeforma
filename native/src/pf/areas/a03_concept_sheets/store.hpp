// Domain: concept-sheet
#pragma once
//企画概要書と版の読み書き (server/src/db/concept-sheet-reads.ts、concept-sheet-persistence.ts)。
//行は Drizzle の select() と同じ形の Json (キーは camelCase、時刻は ISO 文字列)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"

namespace pf::concept_sheets {

using lapilli::Json;

//2026-09-26 より前の形 (design.html を持たない) の行は読まない
bool is_current_format(const Json& row);

std::optional<Json> find_sheet_row(db::Connection& db, const std::string& project_id, const std::string& id);
//新しく更新した順。hasMore を出すため limit + 1 件まで読む
std::vector<Json> list_sheet_rows(db::Connection& db, const std::string& project_id, double limit, double offset);
//自動更新 ON のシート (古く作った順)。project_id が無ければ全プロジェクト
std::vector<Json> list_auto_update_sheet_rows(db::Connection& db, const std::optional<std::string>& project_id);
//rv は JS の Number
std::optional<Json> find_version_row(db::Connection& db, const std::string& sheet_id, double rv);
//[{ rv, kind, createdAt }] (新しい順)
Json list_version_summaries(db::Connection& db, const std::string& sheet_id);

struct VersionWrite {
	std::string id;
	std::string project_id;
	std::int64_t expected_revision = 0;	//0 = 作成
	std::string kind;
	std::string created_by;
	Json design;
	Json source;
	Json visual_refs;
};
struct SavedVersion {
	std::int64_t revision = 0;
	std::int64_t rv = 0;
};
//作成は rv1、作り直し・自動更新は次の番号で版を足す。版が違えば 409、使ったビジュアルが消えていれば 409
SavedVersion persist_version(db::Connection& db, const VersionWrite& write);

//expected は JS の Number
void delete_sheet(db::Connection& db, const std::string& id, const std::string& project_id, double expected);
void set_auto_update(db::Connection& db, const std::string& id, const std::string& project_id, bool enabled);
//空で、UX/ゴールの版が変わっていないときだけキャッチコピーを AI の案で埋める (project-catchcopy-persistence.ts)
bool fill_empty_catchcopy(db::Connection& db, const std::string& project_id, const std::string& text, std::int64_t expected_revision);

}
