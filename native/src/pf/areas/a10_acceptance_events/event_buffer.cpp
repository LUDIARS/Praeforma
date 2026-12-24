// Domain: acceptance-tracking
#include "pf/areas/a10_acceptance_events/event_buffer.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

#include "lapilli/js_math.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a10_acceptance_events/v8_json_error.hpp"
#include "pf/json/js_parse.hpp"

namespace pf::acceptance_events {

using lapilli::Json;

namespace {

//想定した形でない JSON の式も、Node 版 (型の注釈だけの TypeScript) と同じ結果になるように、JS の動きのまま読む

//String(value) (配列は join(','))
std::string js_string(const Json& value) {
	if (value.is_string()) return value.get<std::string>();
	if (value.is_object()) return "[object Object]";
	if (!value.is_array()) return value.is_number() ? lapilli::json::number_to_js_string(value.get<double>()) : value.dump();
	std::string out;
	for (std::size_t i = 0; i < value.size(); ++i) {
		if (i) out += ',';
		if (!value[i].is_null()) out += js_string(value[i]);
	}
	return out;
}

//大小の比較での数への変換 (相手は常に数)。無いキー (undefined) は NaN
double js_number(const Json* value) {
	if (!value) return std::numeric_limits<double>::quiet_NaN();
	if (value->is_number()) return value->get<double>();
	if (value->is_boolean()) return value->get<bool>() ? 1 : 0;
	if (value->is_null()) return 0;
	return lapilli::js_math::js_to_number(js_string(*value));
}

bool truthy(const Json& value) {
	if (value.is_null()) return false;
	if (value.is_boolean()) return value.get<bool>();
	if (value.is_number()) return value.get<double>() != 0 && value.get<double>() == value.get<double>();
	if (value.is_string()) return !value.get_ref<const std::string&>().empty();
	return true;
}

//value.key。null なら TypeError、object 以外は undefined
const Json* property(const Json& value, const char* key) {
	if (value.is_null()) throw std::runtime_error(std::string("Cannot read properties of null (reading '") + key + "')");
	if (!value.is_object()) return nullptr;
	const auto it = value.find(key);
	return it == value.end() ? nullptr : &*it;
}

const Json* own(const Json& object, const char* key) {
	const auto it = object.find(key);
	return it == object.end() ? nullptr : &*it;
}

bool matches(const BufferedEvent& event, const Json& subject) {
	const Json* name = property(subject, "name");
	if (!name || !truthy(*name)) return true;
	return name->is_string() && name->get_ref<const std::string&>() == event.name;
}

bool strictly_equals(double n, const Json* value) { return value && value->is_number() && value->get<double>() == n; }

//p.sequence の添字と length を、配列・文字列・object のどれでも JS と同じに読む
class Sequence {
public:
	explicit Sequence(const Json& value) : value_(value) {
		if (value.is_string()) units_ = lapilli::text::js_length(value.get_ref<const std::string&>());
	}
	//p.sequence[cursor]。無ければ nullptr
	const Json* at(std::size_t cursor) const {
		if (value_.is_null()) throw std::runtime_error("Cannot read properties of null (reading '" + std::to_string(cursor) + "')");
		if (value_.is_array()) return cursor < value_.size() ? &value_[cursor] : nullptr;
		//文字列は 1 文字 (UTF-16) ずつ。name を持たないので、中身は使わない
		static const Json unit = "x";
		if (value_.is_string()) return cursor < units_ ? &unit : nullptr;
		return value_.is_object() ? own(value_, std::to_string(cursor).c_str()) : nullptr;
	}
	//cursor === p.sequence.length
	bool ends_at(std::size_t cursor) const {
		if (value_.is_array()) return cursor == value_.size();
		if (value_.is_string()) return cursor == units_;
		return value_.is_object() && strictly_equals(static_cast<double>(cursor), own(value_, "length"));
	}

private:
	const Json& value_;
	std::size_t units_ = 0;
};

EvalResult result(const char* status, Json observed) { return { status, std::move(observed), std::nullopt }; }

EvalResult eval_sequence(const std::vector<BufferedEvent>& events, const Json& p) {
	const Sequence sequence(p.at("sequence"));
	const Json* within = own(p, "within_ms");
	const double limit = js_number(within);
	std::size_t cursor = 0;
	double first = 0;
	for (const BufferedEvent& event : events) {
		const Json* stage = sequence.at(cursor);
		if (!stage || !truthy(*stage)) break;
		if (!matches(event, *stage)) continue;
		if (cursor == 0) first = event.ts;
		++cursor;
		if (!sequence.ends_at(cursor)) continue;
		const double span = event.ts - first;
		if (within && span > limit) {
			return result("fail", Json{ { "matched", true }, { "span_ms", span }, { "within_ms", *within } });
		}
		return result("pass", Json{ { "span_ms", span } });
	}
	return result("fail", Json{ { "matched_up_to", static_cast<double>(cursor) } });
}

EvalResult eval_count(const std::vector<BufferedEvent>& events, const Json& p) {
	const Json& subject = p.at("count");
	const Json* within = own(p, "within_ms");
	const double limit = js_number(within);
	double matched = 0;
	for (const BufferedEvent& event : events) {
		if (within && !(event.ts - events.front().ts <= limit)) continue;
		if (matches(event, subject)) ++matched;
	}
	Json observed{ { "matched", matched } };
	if (within) observed["within_ms"] = *within;
	bool pass = true;
	if (const Json* eq = own(p, "eq")) {
		pass = strictly_equals(matched, eq);
	} else {
		const Json* ge = own(p, "ge");
		const Json* le = own(p, "le");
		if (ge && matched < js_number(ge)) pass = false;
		if (le && matched > js_number(le)) pass = false;
	}
	return result(pass ? "pass" : "fail", std::move(observed));
}

EvalResult eval_within(const std::vector<BufferedEvent>& events, const Json& p) {
	if (events.empty()) return result("fail", Json{ { "reason", "no_events" } });
	const Json* within = own(p, "within_ms");
	const double limit = js_number(within);
	const double start = events.front().ts;
	for (const BufferedEvent& event : events) {
		if (matches(event, p.at("must_emit")) && event.ts - start <= limit) return result("pass", Json{ { "ts", event.ts - start } });
	}
	Json observed = Json::object();
	if (within) observed["within_ms"] = *within;
	observed["last_ts"] = events.back().ts;
	return result("fail", std::move(observed));
}

}

EvalResult eval_pattern(const std::vector<BufferedEvent>& events, std::string_view expression_json) {
	if (const auto message = json::v8_json_error(expression_json)) return { "error", std::nullopt, u"bad_expression: " + *message };
	const auto pattern = json::js_parse_body(expression_json);
	//js_parse_body は入れ子が 4096 段を超えると読まない (V8 は読む)
	if (!pattern) throw std::runtime_error("expression is nested too deeply");
	if (!pattern->is_object() && !pattern->is_array()) throw std::runtime_error("Cannot use 'in' operator to search for 'sequence' in a primitive");
	if (pattern->is_object()) {
		if (pattern->contains("sequence")) return eval_sequence(events, *pattern);
		if (pattern->contains("count")) return eval_count(events, *pattern);
		if (pattern->contains("must_emit")) return eval_within(events, *pattern);
	}
	return { "error", std::nullopt, u"unknown_pattern_kind" };
}

std::size_t EventBuffers::append(const std::string& run_id, std::vector<BufferedEvent> events) {
	std::lock_guard lock(mutex_);
	//event が 0 件なら置き場も作らない
	if (events.empty()) {
		const auto it = buffers_.find(run_id);
		return it == buffers_.end() ? 0 : it->second.size();
	}
	auto& buffer = buffers_[run_id];
	for (BufferedEvent& event : events) {
		buffer.push_back(std::move(event));
		if (buffer.size() > max_per_run) buffer.pop_front();
	}
	return buffer.size();
}

std::vector<BufferedEvent> EventBuffers::get(const std::string& run_id) const {
	std::lock_guard lock(mutex_);
	const auto it = buffers_.find(run_id);
	return it == buffers_.end() ? std::vector<BufferedEvent>() : std::vector<BufferedEvent>(it->second.begin(), it->second.end());
}

void EventBuffers::clear(const std::string& run_id) {
	std::lock_guard lock(mutex_);
	buffers_.erase(run_id);
}

}
