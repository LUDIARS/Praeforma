// Domain: reference-materials
#include "pf/areas/a09_references/rows.hpp"

#include <string_view>

namespace pf::references {

namespace {

std::string array_literal(const Json& array);

//prepareValue (null は呼び出し側で分ける)
std::string prepared(const Json& value) {
	if (value.is_string()) return value.get<std::string>();
	if (value.is_boolean()) return value.get<bool>() ? "true" : "false";
	if (value.is_number()) return lapilli::json::number_to_js_string(lapilli::json::js_number_value(value));
	if (value.is_array()) return array_literal(value);
	return lapilli::json::stringify(value);
}

//arrayString: Postgres の配列の書き方
std::string array_literal(const Json& array) {
	std::string out = "{";
	for (std::size_t i = 0; i < array.size(); ++i) {
		if (i) out += ",";
		if (array[i].is_null()) {
			out += "NULL";
		} else if (array[i].is_array()) {
			out += array_literal(array[i]);
		} else {
			out += '"';
			for (const char c : prepared(array[i])) {
				if (c == '\\' || c == '"') out += '\\';
				out += c;
			}
			out += '"';
		}
	}
	return out + "}";
}

}

void bind_prepared(db::Statement& stmt, int index, const Json& value) {
	if (value.is_null()) stmt.bind_null(index);
	else stmt.bind_text(index, prepared(value));
}

}
