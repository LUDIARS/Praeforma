// Domain: spec-authoring
#include "pf/text/spec_terms.hpp"

#include <algorithm>
#include <cmath>
#include <concepts>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "lapilli/text.hpp"
#include "pf/text/js_lower.hpp"

namespace pf::text {

using lapilli::Json;

namespace {

constexpr std::size_t kMaxItems = 50; // SPEC_TERMS_MAX_ITEMS

[[noreturn]] void invalid(const std::string& why) { throw std::runtime_error("spec_terms_invalid: " + why); }

//zod の .strict(): 決めたキーがすべてあり、他のキーが無い
void strict_keys(const Json& j, std::initializer_list<const char*> keys) {
	if (!j.is_object()) invalid("not an object");
	if (j.size() != keys.size()) invalid("unexpected keys");
	for (const char* k : keys)
		if (!j.contains(k)) invalid(std::string("missing ") + k);
}

//z.string().trim().min(min).max(max): 前後の空白を除き、UTF-16 の長さで検査した値
std::string trimmed(const Json& j, const char* key, std::size_t min, std::size_t max) {
	const Json& v = j.at(key);
	if (!v.is_string()) invalid(std::string(key) + " not a string");
	std::string t = lapilli::text::js_trim(v.get_ref<const std::string&>());
	const std::size_t len = lapilli::text::js_length(t);
	if (len < min || len > max) invalid(std::string(key) + " length");
	return t;
}

std::optional<std::string> trimmed_nullable(const Json& j, const char* key, std::size_t min, std::size_t max) {
	if (j.at(key).is_null()) return std::nullopt;
	return trimmed(j, key, min, max);
}

double finite_number(const Json& j, const char* key) {
	const Json& v = j.at(key);
	if (!v.is_number()) invalid(std::string(key) + " not a number");
	const double d = lapilli::json::js_number_value(v);
	if (!std::isfinite(d)) invalid(std::string(key) + " not finite");
	return d;
}

std::optional<double> finite_nullable(const Json& j, const char* key) {
	if (j.at(key).is_null()) return std::nullopt;
	return finite_number(j, key);
}

struct Observation {
	double value;
	std::string unit;
};

struct Measurement {
	std::string id, subject, metric, unit, period, target;
	std::optional<Observation> observed;
};

struct Contract {
	std::string id, subject, condition, judgement, reward_content, grant_timing;
	std::optional<double> reward_amount;
	std::optional<std::string> reward_unit;
};

Measurement read_measurement(const Json& j) {
	strict_keys(j, {"id", "subject", "metric", "unit", "method", "period", "target", "observed"});
	Measurement m;
	m.id = trimmed(j, "id", 1, 64);
	m.subject = trimmed(j, "subject", 0, 200);
	m.metric = trimmed(j, "metric", 1, 200);
	m.unit = trimmed(j, "unit", 1, 50);
	trimmed(j, "method", 0, 2000);
	m.period = trimmed(j, "period", 0, 200);
	m.target = trimmed(j, "target", 0, 2000);
	const Json& o = j.at("observed");
	if (!o.is_null()) {
		strict_keys(o, {"value", "unit", "observedAt", "ref"});
		Observation obs{finite_number(o, "value"), trimmed(o, "unit", 1, 50)};
		trimmed_nullable(o, "observedAt", 0, 40);
		trimmed(o, "ref", 1, 500);
		m.observed = std::move(obs);
	}
	return m;
}

Contract read_contract(const Json& j) {
	strict_keys(j, {"id", "subject", "condition", "judgement", "reward", "grantTiming", "exceptions"});
	Contract c;
	c.id = trimmed(j, "id", 1, 64);
	c.subject = trimmed(j, "subject", 0, 200);
	c.condition = trimmed(j, "condition", 0, 2000);
	c.judgement = trimmed(j, "judgement", 0, 2000);
	const Json& r = j.at("reward");
	strict_keys(r, {"content", "amount", "unit"});
	c.reward_content = trimmed(r, "content", 0, 500);
	c.reward_amount = finite_nullable(r, "amount");
	c.reward_unit = trimmed_nullable(r, "unit", 0, 50);
	c.grant_timing = trimmed(j, "grantTiming", 0, 500);
	trimmed(j, "exceptions", 0, 2000);
	return c;
}

//parseSpecTerms の read: 文字列なら JSON.parse、null は []
Json stored_array(const Json& value) {
	Json v = value.is_string() ? lapilli::json::parse(value.get_ref<const std::string&>()) : value;
	if (v.is_null()) v = Json::array();
	if (!v.is_array()) invalid("not an array");
	if (v.size() > kMaxItems) invalid("too many items");
	return v;
}

template <class T, class F>
	requires std::invocable<F&, const Json&>
std::vector<T> read_list(const Json& value, F&& read_one) {
	std::vector<T> out;
	std::vector<std::string> ids;
	for (const Json& item : stored_array(value)) {
		out.push_back(read_one(item));
		if (std::find(ids.begin(), ids.end(), out.back().id) != ids.end()) invalid("duplicate id");
		ids.push_back(out.back().id);
	}
	return out;
}

std::string js_num(double d) { return lapilli::json::number_to_js_string(d); }

std::string join(const std::vector<std::string>& items, const std::string& sep) {
	std::string out;
	for (std::size_t i = 0; i < items.size(); ++i) out += (i ? sep : "") + items[i];
	return out;
}

void add_unique(std::vector<std::string>& set, const std::string& v) {
	if (std::find(set.begin(), set.end(), v) == set.end()) set.push_back(v);
}

Json issue(const char* kind, std::vector<std::string> ids, std::string message) {
	Json j = Json::object();
	j["kind"] = kind;
	j["ids"] = std::move(ids);
	j["message"] = std::move(message);
	return j;
}

}

Json spec_term_issues(const Json& measurements_value, const Json& contracts_value) {
	//zod は measurements を先に検査する。どちらかが壊れていれば例外
	const auto measurements = read_list<Measurement>(measurements_value, read_measurement);
	const auto contracts = read_list<Contract>(contracts_value, read_contract);

	Json issues = Json::array();
	for (const auto& m : measurements) {
		if (m.target.empty())
			issues.push_back(issue("measurement_target_undefined", {m.id}, "計測「" + m.metric + "」の目標・判定条件が未定義です"));
		if (m.observed && m.observed->unit != m.unit)
			issues.push_back(issue("measurement_observed_unit_mismatch", {m.id},
				"計測「" + m.metric + "」の実測値の単位 (" + m.observed->unit + ") が指標の単位 (" + m.unit + ") と違います"));
	}
	//Map<subject + \0 + metric.toLowerCase(), Measurement[]> (最初に出た順)
	std::vector<std::pair<std::string, std::vector<const Measurement*>>> groups;
	for (const auto& m : measurements) {
		std::string key = m.subject + std::string(1, '\0') + js_to_lower(m.metric);
		auto it = std::find_if(groups.begin(), groups.end(), [&](const auto& g) { return g.first == key; });
		if (it == groups.end()) {
			groups.emplace_back(std::move(key), std::vector<const Measurement*>{});
			it = groups.end() - 1;
		}
		it->second.push_back(&m);
	}
	for (const auto& [key, group] : groups) {
		std::vector<std::string> units, periods, ids;
		for (const auto* m : group) {
			add_unique(units, m->unit);
			add_unique(periods, m->period);
			ids.push_back(m->id);
		}
		if (group.size() > 1 && (units.size() > 1 || periods.size() > 1)) {
			std::vector<std::string> shown;
			for (const auto& p : periods) shown.push_back(p.empty() ? "未定義" : p);
			issues.push_back(issue("measurement_metric_conflict", ids,
				"指標「" + group.front()->metric + "」が単位 (" + join(units, " / ") + ") または期間 (" + join(shown, " / ") + ") の違う形で重複しています"));
		}
	}
	for (const auto& c : contracts) {
		const std::string label = c.subject.empty() ? c.id : c.subject;
		if (c.condition.empty()) issues.push_back(issue("contract_condition_undefined", {c.id}, "契約「" + label + "」の成立条件が未定義です"));
		if (c.judgement.empty()) issues.push_back(issue("contract_judgement_undefined", {c.id}, "契約「" + label + "」の判定方法と根拠が未定義です"));
		if (c.reward_content.empty()) issues.push_back(issue("contract_reward_undefined", {c.id}, "契約「" + label + "」の報酬の内容が未定義です"));
		if (c.reward_amount && (!c.reward_unit || c.reward_unit->empty()))
			issues.push_back(issue("contract_reward_unit_missing", {c.id},
				"契約「" + label + "」の報酬の量 (" + js_num(*c.reward_amount) + ") に単位がありません"));
		if (c.grant_timing.empty()) issues.push_back(issue("contract_grant_timing_undefined", {c.id}, "契約「" + label + "」の付与時点が未定義です"));
	}
	return issues;
}

}
