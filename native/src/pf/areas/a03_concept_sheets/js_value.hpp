// Domain: concept-sheet
#pragma once
//保存済みの payload (jsonb) を、TypeScript のコードと同じ読み方で読むための小さな部品
#include <stdexcept>
#include <string>

#include "lapilli/json.hpp"

namespace pf::concept_sheets {

using lapilli::Json;

//v.key。v が null / undefined なら TypeError (Node 版では 500 か「生成に失敗」になる)、object でなければ undefined (nullptr)
inline const Json* prop(const Json* v, const char* key) {
	if (!v || v->is_null()) throw std::runtime_error(std::string("TypeError: Cannot read properties of ") + (v ? "null" : "undefined") + " (reading '" + key + "')");
	if (!v->is_object()) return nullptr;
	const auto it = v->find(key);
	return it == v->end() ? nullptr : &*it;
}
inline const Json* prop(const Json& v, const char* key) { return prop(&v, key); }

//v?.key
inline const Json* maybe_prop(const Json* v, const char* key) { return !v || v->is_null() ? nullptr : prop(v, key); }

//{ key: v } (undefined のキーは JSON.stringify が落とす)
inline void put(Json& out, const char* key, const Json* v) {
	if (v) out[key] = *v;
}

inline bool same_text(const Json* v, const std::string& text) { return v && v->is_string() && v->get_ref<const std::string&>() == text; }

//文字列でなければ例外 (Node 版では text.trim() などが TypeError になる)
inline const std::string& text_of(const Json* v, const char* what) {
	if (!v || !v->is_string()) throw std::runtime_error(std::string("TypeError: ") + what + " is not a string");
	return v->get_ref<const std::string&>();
}

//(v ?? []) を配列として読む。配列でなければ例外
inline const Json& array_or_empty(const Json* v) {
	static const Json empty = Json::array();
	if (!v || v->is_null()) return empty;
	if (!v->is_array()) throw std::runtime_error("TypeError: not an array");
	return *v;
}

}
