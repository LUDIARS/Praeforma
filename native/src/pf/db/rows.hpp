// Domain: native-server
#pragma once
//Drizzle (node-postgres) の select() と同じ形の行オブジェクトを作る
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/db/schema.hpp"

namespace pf::db {

//"SELECT c1, c2, ... FROM table" (列は Drizzle の定義順)
std::string select_from(const Table& table);

//行を JS のオブジェクトにする (キーは Drizzle のキー、順も同じ)。値は Postgres のテキスト出力
lapilli::Json read_row(const std::vector<std::optional<std::string>>& values, const Table& table);
lapilli::Json read_row(const Row& row, const Table& table);

//new Date(text) を Postgres の timestamptz のテキスト出力 ("2026-12-14 09:00:00.123456+00") に当てた結果の
//エポック ms。V8 が Invalid Date にするもの (BC・5 桁以上の年・秒つきの時差・infinity) は空
std::optional<double> v8_date_from_pg_timestamptz(std::string_view text);

//new Date(ms).toISOString() (JSON.stringify(Date) と同じ)。範囲外 (±8.64e15 ms 超) は空
std::string iso_from_ms(std::int64_t ms);

}
