#pragma once
//Drizzle の select() と同じ形の行オブジェクトを作る
#include <cstdint>
#include <string>

#include "lapilli/json.hpp"
#include "lapilli/sqlite.hpp"
#include "pf/db/schema.hpp"

namespace pf::db {

//"SELECT c1, c2, ... FROM table" (列は Drizzle の定義順)
std::string select_from(const Table& table);

//行を JS のオブジェクトにする (キーは Drizzle のキー、順も同じ)
lapilli::Json read_row(const lapilli::sqlite::Statement& row, const Table& table);

//new Date(ms).toISOString() (JSON.stringify(Date) と同じ)。範囲外 (±8.64e15 ms 超) は空
std::string iso_from_ms(std::int64_t ms);

}
