// Domain: notion-sync
#include "pf/areas/a04_notion_sync/js_value.hpp"

#include <chrono>
#include <cmath>
#include <stdexcept>

#include "pf/db/rows.hpp"

namespace pf::notion::js {

const Json* get(const Json* v, const std::string& key) {
	if (nullish(v)) throw std::runtime_error("Cannot read properties of null or undefined");
	if (!v->is_object()) return nullptr;
	const auto it = v->find(key);
	return it == v->end() ? nullptr : &*it;
}

bool truthy(const Json* v) {
	if (nullish(v)) return false;
	if (v->is_boolean()) return v->get<bool>();
	if (v->is_number()) {
		const double d = v->get<double>();
		return d != 0 && !std::isnan(d);
	}
	if (v->is_string()) return !v->get_ref<const std::string&>().empty();
	return true;
}

std::optional<std::string> text(const Json* v) {
	return v && v->is_string() ? std::optional(v->get<std::string>()) : std::nullopt;
}

bool equals(const Json* v, std::string_view expected) { return v && v->is_string() && v->get_ref<const std::string&>() == expected; }

std::string joined(const Json* v) {
	if (nullish(v)) return "";
	if (v->is_string()) return v->get<std::string>();
	if (v->is_boolean()) return v->get<bool>() ? "true" : "false";
	if (v->is_number()) return lapilli::json::number_to_js_string(v->get<double>());
	if (v->is_object()) return "[object Object]";
	std::string out;
	for (std::size_t i = 0; i < v->size(); ++i) out += (i ? "," : "") + joined(&(*v)[i]);
	return out;
}

const Json& array(const Json* v) {
	if (!v || !v->is_array()) throw std::runtime_error("value is not an array");
	return *v;
}

namespace {

//text の先頭の count 桁を読んで取り除く。足りなければ -1
int digits(std::string_view& text, std::size_t count) {
	if (text.size() < count) return -1;
	int value = 0;
	for (std::size_t i = 0; i < count; ++i) {
		if (text[i] < '0' || text[i] > '9') return -1;
		value = value * 10 + (text[i] - '0');
	}
	text.remove_prefix(count);
	return value;
}

bool take(std::string_view& text, char c) {
	if (text.empty() || text.front() != c) return false;
	text.remove_prefix(1);
	return true;
}

}

std::optional<double> date_parse(std::string_view s) {
	int year = 0;
	if (!s.empty() && (s.front() == '+' || s.front() == '-')) {
		const bool negative = s.front() == '-';
		s.remove_prefix(1);
		year = digits(s, 6);
		if (year < 0 || (negative && year == 0)) return std::nullopt;
		if (negative) year = -year;
	} else if ((year = digits(s, 4)) < 0) {
		return std::nullopt;
	}
	int month = 1, day = 1;
	if (take(s, '-')) {
		month = digits(s, 2);
		if (month < 1 || month > 12) return std::nullopt;
		if (take(s, '-')) {
			day = digits(s, 2);
			if (day < 1 || day > 31) return std::nullopt;
		}
	}
	double time = 0;
	if (!s.empty()) {
		if (!take(s, 'T')) return std::nullopt;
		const int hour = digits(s, 2);
		if (hour < 0 || hour > 24 || !take(s, ':')) return std::nullopt;
		const int minute = digits(s, 2);
		if (minute < 0 || minute > 59) return std::nullopt;
		int second = 0, ms = 0;
		if (take(s, ':')) {
			second = digits(s, 2);
			if (second < 0 || second > 59) return std::nullopt;
			if (take(s, '.')) {
				if (s.empty() || s.front() < '0' || s.front() > '9') return std::nullopt;
				//ミリ秒より細かい桁は捨てる
				for (int scale = 100; !s.empty() && s.front() >= '0' && s.front() <= '9'; s.remove_prefix(1), scale /= 10) ms += (s.front() - '0') * scale;
			}
		}
		if (hour == 24 && (minute || second || ms)) return std::nullopt;
		time = ((hour * 60.0 + minute) * 60 + second) * 1000 + ms;
		if (!take(s, 'Z')) {
			//時差の無い時刻は動かす機械の時間帯で変わるので読まない (Notion は必ず Z を付ける)
			if (s.empty() || (s.front() != '+' && s.front() != '-')) return std::nullopt;
			const int sign = s.front() == '-' ? -1 : 1;
			s.remove_prefix(1);
			const int offset_hour = digits(s, 2);
			if (offset_hour < 0 || offset_hour > 23 || !take(s, ':')) return std::nullopt;
			const int offset_minute = digits(s, 2);
			if (offset_minute < 0 || offset_minute > 59) return std::nullopt;
			time -= sign * (offset_hour * 60.0 + offset_minute) * 60000;
		}
		if (!s.empty()) return std::nullopt;
	}
	//400 年ごとに同じ暦なので、std::chrono::year の範囲 (±32767) に収まる年へずらして足す。31 日の無い月は翌月へ送る (V8 と同じ)
	const int cycles = year / 400;
	const auto first = std::chrono::sys_days(std::chrono::year(year - cycles * 400) / std::chrono::month(static_cast<unsigned>(month)) / 1);
	const double days = static_cast<double>(first.time_since_epoch().count()) + cycles * 146097.0 + day - 1;
	const double out = days * 86400000 + time;
	return std::abs(out) <= 8.64e15 ? std::optional(out) : std::nullopt;
}

std::optional<double> date_parse(const Json* v) {
	const auto value = text(v);
	return value ? date_parse(*value) : std::nullopt;
}

std::string iso(double ms) { return db::iso_from_ms(static_cast<std::int64_t>(ms)); }

}
