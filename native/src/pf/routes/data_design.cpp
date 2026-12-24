// Domain: spec-authoring
#include "pf/routes/data_design.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "lapilli/text.hpp"

namespace pf::routes {

using lapilli::Json;

namespace {

//shared/data-design.ts の DATA_TYPES と PROFILE_FIELDS (項目 → 型)
const std::vector<std::string>& data_types() {
	static const std::vector<std::string> types = { "text", "integer", "bigint", "decimal", "boolean", "date", "timestamp", "json", "uuid", "binary" };
	return types;
}

const std::map<std::string, std::string>& profile_fields() {
	static const std::map<std::string, std::string> fields = {
		{ "users.id", "uuid" },
		{ "users.display_name", "text" },
		{ "users.email", "text" },
		{ "users.avatar_url", "text" },
		{ "user_profiles.role_title", "text" },
		{ "user_profiles.bio", "text" },
		{ "user_profiles.expertise", "json" },
		{ "user_profiles.hobbies", "json" },
	};
	return fields;
}

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

//zod v3 の uuidRegex
bool is_uuid(const std::string& s) {
	if (s.size() != 36) return false;
	for (std::size_t i = 0; i < s.size(); ++i) {
		const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
		if (dash ? s[i] != '-' : !is_hex(s[i])) return false;
	}
	return true;
}

bool ascii_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool ascii_digit(char c) { return c >= '0' && c <= '9'; }

///^[a-zA-Z_][a-zA-Z0-9_]{0,62}$/
bool is_name(const std::string& s) {
	if (s.empty() || s.size() > 63) return false;
	if (!ascii_alpha(s[0]) && s[0] != '_') return false;
	return std::all_of(s.begin() + 1, s.end(), [](char c) { return ascii_alpha(c) || ascii_digit(c) || c == '_'; });
}

///^[A-Za-z][A-Za-z0-9_-]{1,62}$/
bool is_project_key(const std::string& s) {
	if (s.size() < 2 || s.size() > 63 || !ascii_alpha(s[0])) return false;
	return std::all_of(s.begin() + 1, s.end(), [](char c) { return ascii_alpha(c) || ascii_digit(c) || c == '_' || c == '-'; });
}

const std::set<std::string>& cernere_types() {
	static const std::set<std::string> types = { "text", "integer", "bigint", "boolean", "timestamp", "json", "uuid" };
	return types;
}

const std::set<std::string>& reserved_columns() {
	static const std::set<std::string> columns = { "user_id", "created_at", "updated_at", "_deleted_columns", "select", "insert", "update",
		"delete", "drop", "alter", "create", "table", "from", "where", "user", "users", "grant", "revoke" };
	return columns;
}

std::string ascii_lower(std::string s) {
	for (char& c : s)
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
	return s;
}

bool blank(const Json& value) { return lapilli::text::js_trim(value.get<std::string>()).empty(); }
std::string str(const Json& obj, const char* key) { return obj.at(key).get<std::string>(); }

Json issue(const std::string& severity, const std::string& path, const std::string& message) {
	Json out = Json::object();
	out["severity"] = severity;
	out["path"] = path;
	out["message"] = message;
	return out;
}

//storageIssues
void storage_issues(const Json& dataset, const Json& field, const std::string& path, Json& issues) {
	const auto add = [&](const char* severity, const char* message) { issues.push_back(issue(severity, path, message)); };
	const Json& storage = field.at("storage");
	const std::string kind = str(storage, "kind");
	const std::string dataset_kind = str(dataset, "kind");
	const std::string type = str(field, "type");
	const std::string protection = str(field, "protection");
	if (kind == "unassigned") add("warning", "保存先が未定です。");
	if (field.at("personalData").get<bool>()) {
		if (dataset_kind != "user") add("error", "個人属性は user データに分類してください。");
		if (protection != "required") add("error", "個人属性は保護必須にしてください。");
		if (kind != "unassigned" && kind != "cernere_profile" && kind != "cernere_project") add("error", "個人属性の正本は Cernere に設定してください。");
	}
	if (kind == "cernere_profile" || kind == "cernere_project") {
		if (dataset_kind != "user") add("error", "Cernere のユーザー領域は user データ用です。");
	}
	if (kind == "cernere_profile" && profile_fields().at(str(storage, "field")) != type) {
		add("error", "共通プロフィールの型と項目の型を一致させてください。");
	}
	if (kind == "cernere_project") {
		if (str(dataset, "cardinality") != "per_user") add("error", "Cr のプロジェクト領域は 1 ユーザー 1 行です。");
		if (field.at("primaryKey").get<bool>()) add("error", "Cr のプロジェクト領域の主キーは user_id です。追加項目を主キーにはできません。");
		if (!cernere_types().count(type)) add("error", "この型は Cr のプロジェクト領域で扱えません。");
		if (!is_project_key(str(storage, "projectKey"))) add("error", "Cr project key は英字始まりの英数字・_・-、2〜63 文字で指定してください。");
		if (blank(storage.at("module"))) add("error", "Cr のモジュールを指定してください。");
		const std::string column = str(storage, "column");
		if (!is_name(column) || reserved_columns().count(ascii_lower(column))) {
			add("error", "Cr の列名は英字・_ 始まりの英数字・_、63 文字以内で指定し、予約列名を避けてください。");
		}
	}
	if (storage.contains("location") && blank(storage.at("location"))) add("warning", "論理的な保存先の名前を記入してください。");
	if (protection == "undecided") add("warning", "保護が必要か決めてください。");
	if (protection == "required") {
		if (blank(field.at("protectionNote"))) add("warning", "保護方法を記入してください。");
		if (blank(field.at("readAccess")) || blank(field.at("writeAccess"))) add("warning", "誰が読めるか・更新できるかを記入してください。");
		if (blank(field.at("retention"))) add("warning", "保持期間・削除方針を記入してください。");
	}
}

//a || b || c (JS の空文字は偽)
std::string first_non_empty(std::initializer_list<std::string> values) {
	std::string last;
	for (const std::string& v : values) {
		if (!v.empty()) return v;
		last = v;
	}
	return last;
}

}

const zod::Schema& data_design_schema() {
	using namespace zod;
	static const auto schema = [] {
		const auto note = string()->max(4000);
		const auto location = [] { return string()->max(500); };
		const auto storage = discriminated_union("kind", {
			{ "unassigned", object({ { "kind", literal("unassigned") } })->strict() },
			{ "cernere_profile", object({ { "kind", literal("cernere_profile") }, { "field", super_refine(string(), [](const Json& v, Context& ctx) {
				if (!profile_fields().count(v.get<std::string>())) ctx.add("Unknown Cernere profile field");
			}) } })->strict() },
			{ "cernere_project", object({ { "kind", literal("cernere_project") }, { "projectKey", string()->max(63) },
				{ "module", string()->max(100) }, { "column", string()->max(63) } })->strict() },
			{ "service_db", object({ { "kind", literal("service_db") }, { "location", location() } })->strict() },
			{ "local", object({ { "kind", literal("local") }, { "location", location() } })->strict() },
			{ "object_storage", object({ { "kind", literal("object_storage") }, { "location", location() } })->strict() },
		});
		const auto uuid = [] { return string()->regex(is_uuid, "Invalid uuid"); };
		const auto field = object({
			{ "id", uuid() }, { "name", string()->max(63) }, { "type", enum_(data_types()) },
			{ "required", boolean() }, { "primaryKey", boolean() }, { "description", note },
			{ "referenceFieldId", nullable(uuid()) }, { "personalData", boolean() },
			{ "protection", enum_({ "undecided", "required", "not_required" }) },
			{ "protectionNote", note }, { "readAccess", note }, { "writeAccess", note }, { "retention", note },
			{ "storage", storage },
		})->strict();
		const auto dataset = object({
			{ "id", uuid() }, { "name", string()->max(63) }, { "label", string()->max(200) },
			{ "purpose", note }, { "kind", enum_({ "master", "user" }) }, { "authority", string()->max(500) },
			{ "cardinality", enum_({ "per_user", "collection" }) }, { "fields", array(field, std::nullopt, 100) },
		})->strict();
		return object({ { "schemaVersion", literal(1) }, { "datasets", array(dataset, std::nullopt, 100) } })->strict();
	}();
	return *schema;
}

const zod::Schema& save_data_design_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "definition", std::shared_ptr<const Schema>(&data_design_schema(), [](const Schema*) {}) },
		{ "expectedRevision", number()->int_()->min(0)->max(2'147'483'646) },
	})->strict();
	return *schema;
}

Json validate_data_design(const Json& design) {
	Json issues = Json::array();
	std::set<std::string> ids, names;
	std::map<std::string, const Json*> fields;
	std::set<std::pair<std::string, std::string>> destinations;
	const auto add = [&](const std::string& path, const std::string& message, const char* severity = "error") {
		issues.push_back(issue(severity, path, message));
	};
	const Json& datasets = design.at("datasets");
	if (datasets.empty()) add("データ設計", "データセットが未定義です。", "warning");
	const auto identity = [&](const std::string& id, const std::string& path) {
		if (ids.count(id)) add(path, "ID が重複しています。");
		ids.insert(id);
	};
	for (const Json& dataset : datasets) {
		const std::string name = str(dataset, "name");
		const std::string path = first_non_empty({ str(dataset, "label"), name, "データセット" });
		identity(str(dataset, "id"), path);
		if (!is_name(name)) add(path, "データセット識別名を英字・_ 始まりの英数字・_、63 文字以内で指定してください。");
		if (names.count(name)) add(path, "データセット識別名が重複しています。");
		names.insert(name);
		if (blank(dataset.at("authority"))) add(path, "権威ソース（誰が正本を管理するか）を記入してください。", "warning");
		if (dataset.at("fields").empty()) add(path, "項目が未定義です。", "warning");
		std::set<std::string> field_names;
		for (const Json& field : dataset.at("fields")) {
			const std::string field_name = str(field, "name");
			const std::string field_path = path + "." + first_non_empty({ field_name, "項目" });
			const std::string id = str(field, "id");
			identity(id, field_path);
			fields[id] = &field;	//Map.set: 後勝ち
			if (!is_name(field_name)) add(field_path, "項目名を英字・_ 始まりの英数字・_、63 文字以内で指定してください。");
			if (field_names.count(field_name)) add(field_path, "データセット内の項目名が重複しています。");
			field_names.insert(field_name);
			if (field.at("primaryKey").get<bool>() && !field.at("required").get<bool>()) add(field_path, "主キー項目は必須にしてください。");
			storage_issues(dataset, field, field_path, issues);
			const Json& storage = field.at("storage");
			if (str(storage, "kind") == "cernere_project") {
				//module はまとまりであって、別の表の名前空間ではない
				const auto target = std::pair{ str(storage, "projectKey"), str(storage, "column") };
				if (destinations.count(target)) add(field_path, "同じ Cr プロジェクトの列を複数項目に割り当てています。参照項目で関係を表してください。");
				destinations.insert(target);
			}
		}
	}
	for (const Json& dataset : datasets) {
		for (const Json& field : dataset.at("fields")) {
			const Json& ref = field.at("referenceFieldId");
			if (ref.is_null() || ref.get<std::string>().empty()) continue;
			const auto it = fields.find(ref.get<std::string>());
			const std::string path = str(dataset, "name") + "." + str(field, "name");
			if (it == fields.end()) add(path, "参照先の項目が見つかりません。");
			else if (str(*it->second, "id") == str(field, "id")) add(path, "項目自身は参照先にできません。");
			else if (str(*it->second, "type") != str(field, "type")) add(path, "参照元と参照先の型を一致させてください。");
		}
	}
	return issues;
}

}
