#include "pf/areas/a06_conversations/js_value.hpp"

#include <cmath>

#include "lapilli/text.hpp"

namespace pf::conversations {

using lapilli::Json;

const Json* present(const Json& value, const char* key) {
	if (!value.is_object()) return nullptr;
	const auto it = value.find(key);
	return it == value.end() || it->is_null() ? nullptr : &*it;
}

bool truthy(const Json* value) {
	if (!value || value->is_null()) return false;
	if (value->is_boolean()) return value->get<bool>();
	if (value->is_string()) return !value->get_ref<const std::string&>().empty();
	if (value->is_number()) {
		const double n = lapilli::json::js_number_value(*value);
		return n != 0 && !std::isnan(n);
	}
	return true;
}

std::string to_js_string(const Json& value) {
	if (value.is_string()) return value.get<std::string>();
	if (value.is_null()) return "null";
	if (value.is_boolean()) return value.get<bool>() ? "true" : "false";
	if (value.is_number()) return lapilli::json::number_to_js_string(lapilli::json::js_number_value(value));
	if (value.is_object()) return "[object Object]";
	std::string out;
	for (std::size_t i = 0; i < value.size(); ++i) {
		if (i) out += ',';
		if (!value[i].is_null()) out += to_js_string(value[i]);
	}
	return out;
}

namespace {

std::string pg_array(const Json& values) {
	std::string out = "{";
	for (std::size_t i = 0; i < values.size(); ++i) {
		if (i) out += ',';
		if (values[i].is_array()) {
			out += pg_array(values[i]);
			continue;
		}
		const auto text = pg_value(values[i]);
		if (!text) {
			out += "NULL";
			continue;
		}
		out += '"';
		for (const char c : *text) {
			if (c == '\\' || c == '"') out += '\\';
			out += c;
		}
		out += '"';
	}
	return out + "}";
}

}

std::optional<std::string> pg_value(const Json& value) {
	if (value.is_null()) return std::nullopt;
	if (value.is_array()) return pg_array(value);
	if (value.is_object()) return lapilli::json::stringify(value);
	return to_js_string(value);
}

Json slice_head(const Json* value, long long end, const std::string& expression) {
	if (!value || value->is_null()) return "";
	if (value->is_string()) return lapilli::text::js_slice(value->get_ref<const std::string&>(), 0, end);
	if (!value->is_array()) throw JsTypeError(expression);
	Json out = Json::array();
	for (const Json& item : *value) {
		if (static_cast<long long>(out.size()) >= end) break;
		out.push_back(item);
	}
	return out;
}

std::string error_string(const std::exception& e) {
	std::string text = e.what();
	const std::string prefix = "postgres: ";
	if (!text.starts_with(prefix)) return text;
	//"重さ:  本文"。DETAIL などの続きは node-postgres の message に入らない
	const std::size_t begin = text.find(":  ", prefix.size());
	if (begin == std::string::npos) return "error: " + text.substr(prefix.size());
	text = text.substr(begin + 3);
	return "error: " + text.substr(0, text.find('\n'));
}

bool is_unique_violation(const std::exception& e) {
	const std::string text = lapilli::text::ascii_lower(error_string(e));
	return text.find("unique") != std::string::npos || text.find("duplicate") != std::string::npos;
}

const std::string& pg_text(const std::string& text) {
	if (text.find('\0') != std::string::npos) throw std::runtime_error("postgres: ERROR:  invalid byte sequence for encoding \"UTF8\": 0x00");
	return text;
}

}
