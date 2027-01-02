// Domain: declared-frontend
#include "pf/areas/a13_frontend/shapes.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <stdexcept>
#include <vector>

#include "lapilli/text.hpp"

namespace pf::frontend {

namespace {

constexpr int kMaxDepth = 24;

const Json& empty_shape() {
	static const Json shape = Json::object();
	return shape;
}

[[noreturn]] void wrong(const std::string& at, const std::string& what) { throw std::invalid_argument((at.empty() ? "全体" : at) + ": " + what); }

const Json* base_shape(std::string_view name) {
	static const std::map<std::string, Json, std::less<>> shapes = {
		{ "text", Json{ { "type", "string" } } },
		{ "integer", Json{ { "type", "integer" } } },
		{ "number", Json{ { "type", "number" } } },
		{ "flag", Json{ { "type", "boolean" } } },
		{ "any", Json::object() },
		{ "iso", Json{ { "type", "string" }, { "description", "ISO 8601 の時刻" } } },
		{ "ms", Json{ { "type", "integer" }, { "description", "時刻 (ミリ秒)" } } },
		{ "sec", Json{ { "type", "integer" }, { "description", "時刻 (秒)" } } },
	};
	const auto it = shapes.find(name);
	return it == shapes.end() ? nullptr : &it->second;
}

Json expand_word(std::string word, const std::string& at) {
	const std::string written = word;
	const bool nullable = word.ends_with('?');
	if (nullable) word.pop_back();
	Json made;
	if (word.starts_with("text:")) {
		std::size_t length = 0;
		const char* end = word.data() + word.size();
		const auto [stop, error] = std::from_chars(word.data() + 5, end, length);
		if (error != std::errc() || stop != end) wrong(at, "知らない型 " + written);
		made = Json{ { "type", "string" }, { "maxLength", length } };
	} else if (word.starts_with('=')) {
		made = Json{ { "type", "string" }, { "enum", lapilli::text::split(word.substr(1), '|') } };
	} else if (const Json* base = base_shape(word)) {
		made = *base;
	} else {
		wrong(at, "知らない型 " + written);
	}
	if (nullable && made.contains("type")) {
		made["type"] = Json::array({ made["type"], "null" });
		if (made.contains("enum")) made["enum"].push_back(nullptr);
	}
	return made;
}

Json expand_at(const Json& spec, const std::string& at, int depth) {
	if (depth > kMaxDepth) wrong(at, "入れ子が深すぎる");
	if (spec.is_string()) return expand_word(spec.get<std::string>(), at);
	if (spec.is_array()) {
		const bool nullable = spec.size() == 2 && spec[1] == "?";
		if (spec.size() != 1 && !nullable) wrong(at, "並びは [中身] か [中身, \"?\"]");
		Json made = Json::object();
		made["type"] = nullable ? Json::array({ "array", "null" }) : Json("array");
		made["items"] = expand_at(spec[0], at + "[]", depth + 1);
		return made;
	}
	if (!spec.is_object()) wrong(at, "型の書き方が違う");
	Json made = Json::object();
	made["type"] = spec.contains("?") ? Json::array({ "object", "null" }) : Json("object");
	if (spec.contains("*")) {
		made["additionalProperties"] = expand_at(spec["*"], at + ".*", depth + 1);
		return made;
	}
	Json properties = Json::object(), required = Json::array();
	for (const auto& [key, each] : spec.items()) {
		if (key == "?") continue;
		const bool optional = key.ends_with('?');
		const std::string name = optional ? key.substr(0, key.size() - 1) : key;
		properties[name] = expand_at(each, at + "." + name, depth + 1);
		if (!optional) required.push_back(name);
	}
	made["properties"] = std::move(properties);
	if (!required.empty()) made["required"] = std::move(required);
	return made;
}

std::vector<std::string> types_of(const Json& schema) {
	std::vector<std::string> out;
	const auto it = schema.find("type");
	if (it == schema.end()) return out;
	if (it->is_string()) out.push_back(it->get<std::string>());
	if (it->is_array()) {
		for (const Json& one : *it) if (one.is_string()) out.push_back(one.get<std::string>());
	}
	return out;
}

bool has_type(const Json& schema, std::string_view name) {
	const auto types = types_of(schema);
	return std::ranges::find(types, name) != types.end();
}

bool is_type(const Json& value, const std::string& type) {
	if (type == "null") return value.is_null();
	if (type == "string") return value.is_string();
	if (type == "boolean") return value.is_boolean();
	if (type == "array") return value.is_array();
	if (type == "object") return value.is_object();
	if (type == "number") return value.is_number();
	if (type == "integer") return value.is_number_integer() || (value.is_number_float() && std::trunc(value.get<double>()) == value.get<double>());
	return true;
}

std::string named(const std::string& at) { return at.empty() ? "入力" : at; }

}

Json expand_shape(const Json& spec, const std::string& at) { return expand_at(spec, at, 0); }

Json expand_input(const Json& fields, const std::string& at) {
	Json made = expand_at(fields.is_null() ? Json::object() : fields, at, 0);
	Json out = Json::object();
	out["type"] = "object";
	out["additionalProperties"] = false;
	out["properties"] = made.contains("properties") ? made["properties"] : Json::object();
	if (made.contains("required")) out["required"] = made["required"];
	return out;
}

std::optional<std::string> mismatch(const Json& schema, const Json& value, const std::string& at) {
	const auto types = types_of(schema);
	if (!types.empty() && std::ranges::none_of(types, [&](const std::string& type) { return is_type(value, type); })) return named(at) + " の型が違う";
	if (const auto it = schema.find("enum"); it != schema.end() && std::ranges::find(*it, value) == it->end()) return named(at) + " に使えない値";
	if (value.is_string()) {
		if (const auto it = schema.find("maxLength"); it != schema.end() && lapilli::text::js_length(value.get<std::string>()) > it->get<std::size_t>()) return named(at) + " が長すぎる";
		return std::nullopt;
	}
	if (value.is_array()) {
		const auto items = schema.find("items");
		for (std::size_t i = 0; items != schema.end() && i < value.size(); ++i) {
			if (auto found = mismatch(*items, value[i], at + "[" + std::to_string(i) + "]")) return found;
		}
		return std::nullopt;
	}
	if (!value.is_object()) return std::nullopt;
	if (const auto required = schema.find("required"); required != schema.end()) {
		for (const Json& name : *required) if (!value.contains(name.get<std::string>())) return (at.empty() ? "" : at + ".") + name.get<std::string>() + " が足りない";
	}
	const auto properties = schema.find("properties");
	const auto rest = schema.find("additionalProperties");
	for (const auto& [name, each] : value.items()) {
		const std::string here = at.empty() ? name : at + "." + name;
		if (properties != schema.end() && properties->contains(name)) {
			if (auto found = mismatch((*properties)[name], each, here)) return found;
		} else if (rest != schema.end() && rest->is_object()) {
			if (auto found = mismatch(*rest, each, here)) return found;
		} else if (rest != schema.end() && *rest == false) {
			return "知らない項目 " + here;
		}
	}
	return std::nullopt;
}

//番号を名前にした組 ({ "0": …, "1": … } か { "*": … }) の、番号の欄 1 つ。画面の道は並びの番号と同じ書き方になる
static const Json* numbered_property(const Json& schema) {
	if (const auto properties = schema.find("properties"); properties != schema.end()) {
		for (const auto& [name, each] : properties->items()) {
			if (!name.empty() && name.find_first_not_of("0123456789") == std::string::npos) return &each;
		}
	}
	const auto rest = schema.find("additionalProperties");
	return rest != schema.end() && rest->is_object() ? &*rest : nullptr;
}

const Json* shape_at(const Json& schema, std::string_view path) {
	const Json* here = &schema;
	std::size_t from = 0;
	while (from < path.size()) {
		std::size_t end = path.find('.', from);
		if (end == std::string_view::npos) end = path.size();
		std::string_view name = path.substr(from, end - from);
		from = end + 1;
		int lists = 0;
		while (name.ends_with("[]")) {
			name.remove_suffix(2);
			++lists;
		}
		if (!name.empty()) {
			const auto properties = here->find("properties");
			const auto rest = here->find("additionalProperties");
			if (properties != here->end() && properties->contains(std::string(name))) here = &(*properties)[std::string(name)];
			else if (rest != here->end() && rest->is_object()) here = &*rest;
			else if (properties == here->end() && (types_of(*here).empty() || has_type(*here, "object"))) return &empty_shape();
			else return nullptr;
		}
		for (; lists > 0; --lists) {
			if (const auto items = here->find("items"); items != here->end()) here = &*items;
			else if (const Json* numbered = numbered_property(*here)) here = numbered;
			else if (types_of(*here).empty()) return &empty_shape();
			else return nullptr;
		}
	}
	return here;
}

std::string type_words(const Json& schema) {
	const auto types = types_of(schema);
	std::string out;
	if (const auto values = schema.find("enum"); values != schema.end()) {
		for (const Json& one : *values) if (one.is_string()) out += (out.empty() ? "" : "、") + one.get<std::string>();
	} else if (const auto note = schema.find("description"); note != schema.end() && note->is_string()) {
		out = note->get<std::string>();
	} else {
		static const std::map<std::string, std::string> words = { { "string", "文字" }, { "integer", "整数" }, { "number", "数" }, { "boolean", "真偽" }, { "array", "並び" }, { "object", "組" } };
		for (const std::string& type : types) if (const auto it = words.find(type); it != words.end()) out = it->second;
		if (out.empty()) return "決まっていない";
	}
	if (std::ranges::find(types, "null") != types.end()) out += " (空あり)";
	return out;
}

}
