// Domain: native-server
#include "pf/db/rows.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

#include "lapilli/js_math.hpp"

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

//年月日 → 1970-01-01 からの日数 (civil_from_days の逆)
std::int64_t days_from_civil(std::int64_t y, unsigned m, unsigned d) {
	y -= m <= 2;
	const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
	const unsigned yoe = static_cast<unsigned>(y - era * 400);
	const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
	const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

bool read_digits(std::string_view s, std::size_t& at, std::size_t count, int& out) {
	if (at + count > s.size()) return false;
	out = 0;
	for (std::size_t i = 0; i < count; ++i) {
		const char c = s[at + i];
		if (c < '0' || c > '9') return false;
		out = out * 10 + (c - '0');
	}
	at += count;
	return true;
}

//pg-types の jsonb (JSON.parse) のあと、Drizzle の PgJsonb は文字列ならもう一度 JSON.parse を試す (失敗すればそのまま)
//  入れ子は受ける側 (json/js_parse) と同じ 4096 段まで。既定の上限のままだと、保存できた行が読めなくなる
constexpr lapilli::json::JsonLimits column_limits{ lapilli::unlimited, lapilli::unlimited, 4096 };
lapilli::Json parse_jsonb_column(std::string_view text) {
	lapilli::Json value;
	try {
		value = lapilli::json::parse(text, column_limits);
	} catch (const lapilli::json::JsonError&) {
		throw std::runtime_error("invalid JSON in a jsonb column");
	}
	if (value.is_string()) {
		if (auto again = lapilli::json::try_parse(value.get_ref<const std::string&>(), column_limits)) return *again;
	}
	return value;
}

lapilli::Json js_number(double d) {
	if (lapilli::js_math::js_is_safe_integer(d)) return static_cast<std::int64_t>(d);
	return d;
}

}

std::optional<double> v8_date_from_pg_timestamptz(std::string_view s) {
	//年: V8 の旧形式の解釈で 0..49 → 2000 年代、50..99 → 1900 年代。5 桁以上はそのまま (Date の範囲外は Invalid Date)
	std::size_t at = 0;
	int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
	std::size_t year_digits = 0;
	while (year_digits < s.size() && s[year_digits] >= '0' && s[year_digits] <= '9') ++year_digits;
	if (year_digits < 4 || year_digits > 6 || !read_digits(s, at, year_digits, year)) return std::nullopt;
	if (year <= 49) year += 2000;
	else if (year <= 99) year += 1900;
	if (at >= s.size() || s[at++] != '-' || !read_digits(s, at, 2, month)) return std::nullopt;
	if (at >= s.size() || s[at++] != '-' || !read_digits(s, at, 2, day)) return std::nullopt;
	if (at >= s.size() || s[at++] != ' ' || !read_digits(s, at, 2, hour)) return std::nullopt;
	if (at >= s.size() || s[at++] != ':' || !read_digits(s, at, 2, minute)) return std::nullopt;
	if (at >= s.size() || s[at++] != ':' || !read_digits(s, at, 2, second)) return std::nullopt;
	int ms = 0;
	if (at < s.size() && s[at] == '.') {
		++at;
		int digits = 0;
		while (at < s.size() && s[at] >= '0' && s[at] <= '9') {
			if (digits < 3) ms = ms * 10 + (s[at] - '0');
			++digits;
			++at;
		}
		if (digits == 0) return std::nullopt;
		for (int i = digits; i < 3; ++i) ms *= 10;
	}
	//時差: ±HH か ±HH:MM。秒つき (±HH:MM:SS) と BC は V8 が Invalid Date にする
	if (at >= s.size() || (s[at] != '+' && s[at] != '-')) return std::nullopt;
	const int sign = s[at++] == '-' ? -1 : 1;
	int oh = 0, om = 0;
	if (!read_digits(s, at, 2, oh)) return std::nullopt;
	if (at < s.size() && s[at] == ':') {
		++at;
		if (!read_digits(s, at, 2, om)) return std::nullopt;
	}
	if (at != s.size()) return std::nullopt;
	if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 24 || minute > 59 || second > 59) return std::nullopt;
	const double days = static_cast<double>(days_from_civil(year, static_cast<unsigned>(month), 1)) + (day - 1);
	const double local = days * 86400000.0 + hour * 3600000.0 + minute * 60000.0 + second * 1000.0 + ms;
	const double utc = local - sign * (oh * 3600000.0 + om * 60000.0);
	if (std::fabs(utc) > 8.64e15) return std::nullopt;
	return utc;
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

lapilli::Json read_row(const std::vector<std::optional<std::string>>& values, const Table& table) {
	if (values.size() != table.columns.size()) throw std::logic_error("column count mismatch for " + table.name);
	lapilli::Json out = lapilli::Json::object();
	for (std::size_t i = 0; i < table.columns.size(); ++i) {
		const Column& col = table.columns[i];
		if (!values[i]) {
			out[col.key] = nullptr;
			continue;
		}
		const std::string& text = *values[i];
		switch (col.kind) {
		case ColumnKind::text:
			out[col.key] = text;
			break;
		case ColumnKind::integer:
			//int4 は pg-types が parseInt する
			out[col.key] = std::strtoll(text.c_str(), nullptr, 10);
			break;
		case ColumnKind::bigint_number:
			//int8 は文字列で届き、Drizzle が Number() にする (2^53 を超える値は丸まる)
			out[col.key] = js_number(lapilli::js_math::js_to_number(text));
			break;
		case ColumnKind::real:
			//float4 は pg-types が parseFloat する (NaN・Infinity は JSON で null)
			out[col.key] = js_number(std::strtod(text.c_str(), nullptr));
			break;
		case ColumnKind::boolean:
			out[col.key] = text == "t";
			break;
		case ColumnKind::timestamptz: {
			const auto ms = v8_date_from_pg_timestamptz(text);
			if (!ms) {
				out[col.key] = nullptr;	//Invalid Date は JSON で null
			} else {
				const std::string iso = iso_from_ms(static_cast<std::int64_t>(*ms));
				out[col.key] = iso.empty() ? lapilli::Json(nullptr) : lapilli::Json(iso);
			}
			break;
		}
		case ColumnKind::jsonb:
			out[col.key] = parse_jsonb_column(text);
			break;
		}
	}
	return out;
}

lapilli::Json read_row(const Row& row, const Table& table) {
	std::vector<std::optional<std::string>> values;
	values.reserve(static_cast<std::size_t>(row.columns()));
	for (int i = 0; i < row.columns(); ++i) values.push_back(row.optional_text(i));
	return read_row(values, table);
}

}
