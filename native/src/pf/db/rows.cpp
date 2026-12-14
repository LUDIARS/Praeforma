#include "pf/db/rows.hpp"

#include <cstdio>
#include <stdexcept>


namespace pf::db {

std::string select_from(const Table& table) {
	std::string sql = "SELECT ";
	for (std::size_t i = 0; i < table.columns.size(); ++i) {
		if (i) sql += ", ";
		sql += '"' + table.columns[i].name + '"';
	}
	return sql + " FROM \"" + table.name + "\"";
}

namespace {

//1970-01-01 からの日数 → 年月日 (Howard Hinnant の civil_from_days)
void civil_from_days(std::int64_t z, std::int64_t& y, unsigned& m, unsigned& d) {
	z += 719468;
	const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
	const unsigned doe = static_cast<unsigned>(z - era * 146097);
	const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = static_cast<std::int64_t>(yoe) + era * 400;
	const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	const unsigned mp = (5 * doy + 2) / 153;
	d = doy - (153 * mp + 2) / 5 + 1;
	m = mp < 10 ? mp + 3 : mp - 9;
	if (m <= 2) ++y;
}

//Drizzle は JSON 列を JSON.parse する。壊れた値は Node 版でも例外 (= 500) になる
lapilli::Json parse_json_column(const std::string& text) {
	try {
		return lapilli::json::parse(text);
	} catch (const lapilli::json::JsonError&) {
		throw std::runtime_error("invalid JSON in a json column");
	}
}

}

std::string iso_from_ms(std::int64_t ms) {
	constexpr std::int64_t limit = 8640000000000000;
	if (ms > limit || ms < -limit) return "";
	std::int64_t days = ms / 86400000;
	std::int64_t rem = ms % 86400000;
	if (rem < 0) {
		rem += 86400000;
		--days;
	}
	std::int64_t y = 0;
	unsigned m = 0, d = 0;
	civil_from_days(days, y, m, d);
	const int hh = static_cast<int>(rem / 3600000), mi = static_cast<int>(rem / 60000 % 60);
	const int ss = static_cast<int>(rem / 1000 % 60), msec = static_cast<int>(rem % 1000);
	char buf[48];
	if (y >= 0 && y <= 9999) {
		std::snprintf(buf, sizeof buf, "%04lld-%02u-%02uT%02d:%02d:%02d.%03dZ", static_cast<long long>(y), m, d, hh, mi, ss, msec);
	} else {
		std::snprintf(buf, sizeof buf, "%c%06lld-%02u-%02uT%02d:%02d:%02d.%03dZ", y < 0 ? '-' : '+',
			static_cast<long long>(y < 0 ? -y : y), m, d, hh, mi, ss, msec);
	}
	return buf;
}

lapilli::Json read_row(const lapilli::sqlite::Statement& row, const Table& table) {
	lapilli::Json out = lapilli::Json::object();
	for (std::size_t i = 0; i < table.columns.size(); ++i) {
		const Column& col = table.columns[i];
		const int idx = static_cast<int>(i);
		if (row.column_is_null(idx)) {
			out[col.key] = nullptr;
			continue;
		}
		switch (col.kind) {
		case ColumnKind::text:
			out[col.key] = row.column_text(idx);
			break;
		case ColumnKind::integer:
			//better-sqlite3 は INTEGER を Number にする (2^53 を超える値は丸まる)
		{
			const std::int64_t v = row.column_int64(idx);
			if (v > -(1ll << 53) && v < (1ll << 53)) out[col.key] = v;
			else out[col.key] = static_cast<double>(v);
			break;
		}
		case ColumnKind::timestamp_ms: {
			const std::string iso = iso_from_ms(row.column_int64(idx));
			if (iso.empty()) out[col.key] = nullptr;	//Invalid Date は JSON で null
			else out[col.key] = iso;
			break;
		}
		case ColumnKind::boolean:
			out[col.key] = row.column_int64(idx) != 0;
			break;
		case ColumnKind::json:
			out[col.key] = parse_json_column(row.column_text(idx));
			break;
		}
	}
	return out;
}

}
