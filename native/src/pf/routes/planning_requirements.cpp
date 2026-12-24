// Domain: spec-authoring
#include "pf/routes/planning_requirements.hpp"

#include <algorithm>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "pf/json/js_parse.hpp"
#include "pf/routes/fragment_core.hpp"
#include "pf/routes/spec_schemas.hpp"
#include "pf/zod/zod.hpp"

namespace pf::routes {

using lapilli::Json;

namespace {

Json parse_json(std::string_view text) {
	auto value = json::js_parse_body(text);
	if (!value) throw std::runtime_error("stored json is broken");
	return std::move(*value);
}

const Json* member(const Json& value, const char* key) {
	if (!value.is_object()) return nullptr;
	const auto it = value.find(key);
	return it == value.end() || it->is_null() ? nullptr : &*it;
}

//parseSpecTerms の片方: jsonb の列。文字列ならもう一度 JSON として読み、null は [] にして検査する (壊れていれば例外 = 500)
Json spec_terms(const db::Row& row, int column, const zod::SchemaPtr& schema) {
	Json value = row.is_null(column) ? Json() : parse_json(row.text(column));
	if (value.is_string()) value = parse_json(value.get<std::string>());
	else if (value.is_null()) value = Json::array();
	auto parsed = zod::safe_parse(*schema, &value);
	if (!parsed.success()) throw std::runtime_error("stored spec terms are invalid");
	return std::move(*parsed.data);
}

std::string text(const Json& item, const char* key) { return item.at(key).get<std::string>(); }
std::string number(const Json& value) { return lapilli::json::number_to_js_string(lapilli::json::js_number_value(value)); }

//terms: 空でない項目を「名前 値」の行にする
std::string terms(std::initializer_list<std::pair<const char*, std::string>> fields) {
	std::string out;
	for (const auto& [label, value] : fields) {
		if (value.empty()) continue;
		if (!out.empty()) out += "\n";
		out += std::string(label) + " " + value;
	}
	return out;
}

std::string measurement_text(const Json& item) {
	const Json& observed = item.at("observed");
	const Json* at = member(observed, "observedAt");
	return terms({ { "指標", text(item, "metric") }, { "対象", text(item, "subject") }, { "単位", text(item, "unit") }, { "方法", text(item, "method") },
		{ "期間", text(item, "period") }, { "目標", text(item, "target") },
		{ "実測", observed.is_null() ? "未計測" : number(observed.at("value")) + " " + text(observed, "unit") },
		{ "観測日時", at ? at->get<std::string>() : "" }, { "根拠", observed.is_null() ? "" : text(observed, "ref") } });
}

std::string contract_text(const Json& item) {
	const Json& source = item.at("reward");
	std::string reward = text(source, "content");
	const auto append = [&](const std::string& part) {
		if (!part.empty()) reward += (reward.empty() ? "" : " ") + part;
	};
	if (const Json* amount = member(source, "amount")) append(number(*amount));
	if (const Json* unit = member(source, "unit")) append(unit->get<std::string>());
	return terms({ { "契約", text(item, "id") }, { "対象", text(item, "subject") }, { "条件", text(item, "condition") }, { "判定", text(item, "judgement") },
		{ "報酬", reward }, { "付与時点", text(item, "grantTiming") }, { "例外", text(item, "exceptions") } });
}

//value ?? [] を順に回す。文字列は 1 文字ずつ回っても当たるものが無いので空と同じ。ほかは TypeError = 500
const Json& iterable(const Json* value) {
	static const Json none = Json::array();
	if (!value || value->is_string()) return none;
	if (!value->is_array()) throw std::runtime_error("value is not iterable");
	return *value;
}

//implementationBySpec: 再構築の記録から、仕様ごとの出典の断片と実装の状態 (最初に出た順、重複なし)
std::map<std::string, std::vector<std::string>> implementation_by_spec(db::Connection& db, const std::string& pid) {
	std::map<std::string, std::string> states;
	auto fragments = db.prepare("SELECT f.id,f.implementation_state FROM spec_fragments f\n"
		"      JOIN spec_reconstruction_fragments r ON r.fragment_id=f.id\n"
		"      WHERE f.project_id=? AND r.disposition='integrated'");
	fragments.bind_all(pid);
	fragments.for_each([&](const db::Row& row) { states.emplace(row.text(0), row.text(1)); });
	std::map<std::string, std::vector<std::string>> out;
	auto logs = db.prepare("SELECT payload FROM spec_version_logs WHERE project_id=? AND kind='reconstruction' ORDER BY revision");
	logs.bind_all(pid);
	logs.for_each([&](const db::Row& row) {
		Json payload = parse_json(row.text(0));
		if (payload.is_string()) payload = parse_json(payload.get<std::string>());
		if (payload.is_null()) throw std::runtime_error("Cannot read properties of null (reading 'changes')");
		for (const Json& change : iterable(member(payload, "changes"))) {
			if (change.is_null()) throw std::runtime_error("Cannot read properties of null (reading 'id')");
			const Json* id = member(change, "id");
			if (!id || !id->is_string() || id->get_ref<const std::string&>().empty()) continue;
			auto& items = out[id->get<std::string>()];
			const Json* after = member(change, "after");
			for (const Json& fragment : iterable(after ? member(*after, "fragmentIds") : nullptr)) {
				const auto state = fragment.is_string() ? states.find(fragment.get<std::string>()) : states.end();
				if (state == states.end()) continue;
				const std::string line = state->first + " " + state->second;
				if (std::find(items.begin(), items.end(), line) == items.end()) items.push_back(line);
			}
		}
	});
	return out;
}

std::string version_label(const Json& head) { return number(head.at("major")) + "." + number(head.at("minor")) + "." + number(head.at("patch")); }

}

Json read_planning_requirements(db::Connection& db, const std::string& pid, const std::optional<std::string>& scene_guid) {
	const std::string scope = scene_guid
		? " AND EXISTS (SELECT 1 FROM unity_scene_specs b WHERE b.project_id=s.project_id AND b.scene_guid=? AND b.spec_id=s.id)" : "";
	const auto bind = [&](db::Statement& stmt) {
		stmt.bind_text(1, pid);
		if (scene_guid) stmt.bind_text(2, *scene_guid);
	};
	std::map<std::string, Json> acceptance;
	auto criteria = db.prepare("SELECT a.spec_id,a.text,a.level,a.expression,a.kind,a.enabled FROM spec_acceptance a\n"
		"      JOIN specs s ON s.id=a.spec_id\n"
		"      WHERE s.project_id=? AND s.deleted_at IS NULL" + scope + " ORDER BY a.ordinal,a.id");
	bind(criteria);
	criteria.for_each([&](const db::Row& row) {
		std::string line = "[";
		for (const std::string& part : { std::string(row.text(2)), std::string(row.text(4)), std::string(row.text(5) == "t" ? "" : "無効") })
			if (!part.empty()) line += (line.size() > 1 ? " / " : "") + part;
		line += "] " + std::string(row.text(1));
		if (!row.text(3).empty()) line += "\n" + std::string(row.text(3));
		acceptance.try_emplace(std::string(row.text(0)), Json::array()).first->second.push_back(std::move(line));
	});
	const auto implementation = implementation_by_spec(db, pid);
	const std::string project_version = version_label(routes::load_spec_head(db, pid));
	const auto measurements_schema = routes::spec_measurements_schema(), contracts_schema = routes::spec_contracts_schema();
	Json out = Json::array();
	auto specs = db.prepare("SELECT s.id,s.code,s.title,s.description,s.version,s.status,s.measurements,s.contracts\n"
		"      FROM specs s WHERE s.project_id=? AND s.deleted_at IS NULL" + scope + " ORDER BY s.code,s.id");
	bind(specs);
	specs.for_each([&](const db::Row& row) {
		const std::string id(row.text(0));
		Json measurements = Json::array(), contracts = Json::array(), states = Json::array();
		for (const Json& item : spec_terms(row, 6, measurements_schema)) measurements.push_back(measurement_text(item));
		for (const Json& item : spec_terms(row, 7, contracts_schema)) contracts.push_back(contract_text(item));
		if (const auto it = implementation.find(id); it != implementation.end())
			for (const auto& line : it->second) states.push_back(line);
		if (states.empty()) states.push_back("unverified");
		const auto rows = acceptance.find(id);
		Json spec = Json::object();
		spec["id"] = id;
		spec["code"] = std::string(row.text(1));
		spec["title"] = std::string(row.text(2));
		spec["description"] = std::string(row.text(3));
		spec["version"] = std::stod(std::string(row.text(4)));
		spec["projectVersion"] = project_version;
		spec["status"] = std::string(row.text(5));
		spec["acceptance"] = rows == acceptance.end() ? Json::array() : rows->second;
		spec["measurements"] = std::move(measurements);
		spec["contracts"] = std::move(contracts);
		spec["implementation"] = std::move(states);
		out.push_back(std::move(spec));
	});
	return out;
}

}
