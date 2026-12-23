#include "pf/areas/a05_studio/suggest.hpp"

#include <initializer_list>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "lapilli/text.hpp"
#include "pf/areas/a10_acceptance_events/v8_json_error.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"

namespace pf::studio {

using lapilli::Json;

namespace {

#define PF_PRIORITY "must / should / could / wont (MoSCoW)"
#define PF_CATEGORY "behavior / appearance / data / interaction"
#define PF_LEVEL "manual (人が確認) / assertion (述語) / event (時間軸パターン)"

//--- JS の値の扱い ---

//value.key。null は TypeError、object でなければ undefined (nullptr)
const Json* property(const Json& value, const char* key) {
	if (value.is_null()) throw std::runtime_error(std::string("Cannot read properties of null (reading '") + key + "')");
	if (!value.is_object()) return nullptr;
	const auto it = value.find(key);
	return it == value.end() ? nullptr : &*it;
}
//value.key ?? undefined
const Json* present(const Json& value, const char* key) {
	const Json* v = property(value, key);
	return v && !v->is_null() ? v : nullptr;
}

//String(value)
std::string js_string(const Json& value) {
	if (value.is_string()) return value.get<std::string>();
	if (value.is_null()) return "null";
	if (value.is_boolean()) return value.get<bool>() ? "true" : "false";
	if (value.is_number()) return lapilli::json::number_to_js_string(lapilli::json::js_number_value(value));
	if (value.is_array()) {
		std::string out;
		for (std::size_t i = 0; i < value.size(); ++i) {
			if (i) out += ",";
			if (!value[i].is_null()) out += js_string(value[i]);
		}
		return out;
	}
	//自前の toString (JSON なので関数ではない) があると、文字列にできない
	if (value.contains("toString")) throw std::runtime_error("Cannot convert object to primitive value");
	return "[object Object]";
}
std::string text_or(const Json& value, const char* key, const char* fallback) {
	const Json* v = present(value, key);
	return v ? js_string(*v) : fallback;
}
std::string one_of(const Json& value, const char* key, std::initializer_list<std::string_view> allowed, const char* fallback) {
	const Json* v = property(value, key);
	if (v && v->is_string())
		for (const auto item : allowed)
			if (v->get_ref<const std::string&>() == item) return std::string(item);
	return fallback;
}
//Array.isArray(value.key) ? value.key.map(fn) : []
template <class F>
Json map_array(const Json* list, F&& fn) {
	Json out = Json::array();
	if (list && list->is_array())
		for (const Json& item : *list) out.push_back(fn(item));
	return out;
}
//(output.key ?? []).map(fn)。配列でなければ TypeError
template <class F>
Json map_required(const Json& output, const char* key, F&& fn) {
	const Json* list = present(output, key);
	if (list && !list->is_array()) throw std::runtime_error(std::string("(output.") + key + " ?? []).map is not a function");
	return map_array(list, fn);
}

Json normalize_requirement(const Json& r) {
	const std::string title = lapilli::text::js_slice(text_or(r, "title", "(untitled)"), 0, 200);
	return Json{
		{ "title", title },
		{ "description", text_or(r, "description", "") },
		{ "priority", one_of(r, "priority", { "must", "should", "could", "wont" }, "should") },
		{ "category", one_of(r, "category", { "behavior", "appearance", "data", "interaction" }, "behavior") },
		{ "preconditions", map_array(property(r, "preconditions"), js_string) },
		{ "postconditions", map_array(property(r, "postconditions"), js_string) },
		{ "acceptance", map_array(property(r, "acceptance"), [](const Json& a) {
			const std::string text = text_or(a, "text", "");
			const Json* expression = property(a, "expression");
			return Json{
				{ "text", text },
				{ "level", one_of(a, "level", { "manual", "assertion", "event" }, "manual") },
				{ "kind", one_of(a, "kind", { "negative" }, "positive") },
				{ "expression", expression ? *expression : Json(nullptr) },
			};
		}) },
	};
}

Json named(const Json& entry) {
	return Json{ { "name", text_or(entry, "name", "") }, { "description", text_or(entry, "description", "") } };
}

}

std::string suggest_prompt(const SuggestInput& input) {
	const char* kind = input.target_kind == "domain" ? "ドメイン" : input.target_kind == "transition" ? "画面遷移" : "シーン";
	std::vector<std::string> lines = {
		"あなたはゲーム/アプリ開発の要件定義アシスタントです。",
		"プロジェクト「" + input.project_name + "」の " + kind + "「" + input.target_name + "」に対する要件定義 (requirements) を提案してください。",
	};
	if (!input.target_description.empty()) lines.push_back("対象の概要: " + input.target_description);
	if (!input.existing_titles.empty()) lines.push_back("既存の要件 (重複を避ける): " + lapilli::text::js_join(input.existing_titles, " / "));
	if (!input.note.empty()) lines.push_back("プランナーからの補足/今やりたいこと: " + input.note);
	//Node 版は .filter(Boolean) で、区切りの空行も落とす
	lines.insert(lines.end(), {
		"各要件には回帰テスト用の acceptance 条件も設計してください。",
		"priority は " PF_PRIORITY "、 category は " PF_CATEGORY "、 acceptance.level は " PF_LEVEL "、 acceptance.kind は positive/negative。",
		"出力は次の JSON のみ (説明文・前置きなし):",
		R"({"requirements":[{"title":"...","description":"...","priority":"should","category":"behavior","preconditions":["..."],"postconditions":["..."],"acceptance":[{"text":"...","level":"manual","kind":"positive"}]}]})",
		"日本語で、 3〜6 件程度。",
	});
	return lapilli::text::js_join(lines, "\n");
}

std::string ingest_prompt(const std::string& project_name, const std::string& material, const std::string& kind) {
	return lapilli::text::js_join({
		"あなたはゲーム/アプリ開発の要件定義アシスタントです。",
		"プロジェクト「" + project_name + "」のベーススペックを作るため、 以下の資料 (種別: " + kind + ") を読み、",
		"ドメイン (役割/領域) と シーン (画面/場面) を抽出し、 それぞれの初期要件を提案してください。",
		"",
		"--- 資料ここから ---",
		lapilli::text::js_slice(material, 0, 24000),
		"--- 資料ここまで ---",
		"",
		"requirements[].priority は " PF_PRIORITY "、 category は " PF_CATEGORY "、 acceptance.level は " PF_LEVEL "。",
		"出力は次の JSON のみ (説明文なし):",
		R"({"domains":[{"name":"...","description":"..."}],"scenes":[{"name":"...","description":"..."}],"requirements":[{"targetKind":"domain","targetName":"...","title":"...","description":"...","priority":"should","category":"behavior","preconditions":[],"postconditions":[],"acceptance":[{"text":"...","level":"manual","kind":"positive"}]}]})",
		"日本語で。",
	}, "\n");
}

Json model_json(std::string_view output) {
	const std::string trimmed = lapilli::text::js_trim(output);
	std::string_view body = trimmed;
	//```json ... ``` の囲みがあれば中だけを見る (json の字に括弧は無いので、除かなくても同じ)
	if (const auto open = body.find("```"); open != body.npos)
		if (const auto close = body.find("```", open + 3); close != body.npos) body = body.substr(open + 3, close - open - 3);
	const auto start = body.find_first_of("[{");
	const auto end = start == body.npos ? body.npos : body.rfind(body[start] == '{' ? '}' : ']');
	if (end == body.npos || end <= start)
		throw http::AppError("llm_no_json", 502, Json{ { "excerpt", lapilli::text::js_slice(trimmed, 0, 500) } });
	const std::string_view slice = body.substr(start, end - start + 1);
	if (const auto reason = json::v8_json_error(slice)) {
		throw http::AppError("llm_bad_json", 502,
			Json{ { "reason", "SyntaxError: " + json::utf16_to_utf8(*reason) }, { "excerpt", lapilli::text::js_slice(slice, 0, 500) } });
	}
	auto value = json::js_parse_body(slice);
	if (!value) throw std::runtime_error("model output is nested too deeply");
	return std::move(*value);
}

Json suggested_requirements(const Json& output) { return map_required(output, "requirements", normalize_requirement); }

Json ingest_proposal(const Json& output) {
	Json requirements = map_required(output, "requirements", [](const Json& r) {
		Json out = normalize_requirement(r);
		out["targetKind"] = one_of(r, "targetKind", { "scene" }, "domain");
		out["targetName"] = text_or(r, "targetName", "");
		return out;
	});
	Json domains = map_required(output, "domains", named);
	Json scenes = map_required(output, "scenes", named);
	return Json{ { "domains", std::move(domains) }, { "scenes", std::move(scenes) }, { "requirements", std::move(requirements) } };
}

}
