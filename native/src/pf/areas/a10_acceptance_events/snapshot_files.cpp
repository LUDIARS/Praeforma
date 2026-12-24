// Domain: acceptance-tracking
#include "pf/areas/a10_acceptance_events/snapshot_files.hpp"

#include <algorithm>
#include <set>

#include "lapilli/text.hpp"
#include "pf/areas/a10_acceptance_events/v8_json_error.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/routes/export.hpp"

namespace pf::branch_snapshot {

using lapilli::Json;

namespace {

///(?:By|UserId|DisplayName)$/
bool is_personal(std::string_view key) { return key.ends_with("By") || key.ends_with("UserId") || key.ends_with("DisplayName"); }

Json normalize(const Json& value) {
	if (value.is_array()) {
		Json out = Json::array();
		for (const Json& item : value) out.push_back(normalize(item));
		return out;
	}
	if (!value.is_object()) return value;
	std::vector<std::string> keys;
	for (const auto& [key, item] : value.items()) {
		if (!is_personal(key)) keys.push_back(key);
	}
	std::sort(keys.begin(), keys.end(), lapilli::text::JsLess());
	Json out = Json::object();
	for (const std::string& key : keys) out[key] = normalize(value.at(key));
	return out;
}

std::string ensure_newline(std::string text) {
	if (!text.ends_with('\n')) text += '\n';
	return text;
}

}

std::string stable_json(const Json& value) { return lapilli::json::stringify(normalize(value), 2) + "\n"; }

std::vector<SnapshotFile> build_snapshot_files(const Json& model, const std::string& spec_version) {
	const std::string dir = std::string(snapshot_dir) + "/";
	std::vector<SnapshotFile> files = {
		{ dir + "model.json", stable_json(model) },
		{ dir + "spec.md", ensure_newline(routes::export_spec_markdown(model)) },
		{ dir + "flow.mmd", ensure_newline(routes::export_flow_mermaid(model)) },
	};
	Json names = Json::array();
	for (const SnapshotFile& file : files) names.push_back(file.path);
	const Json manifest{ { "format", 1 }, { "project", model.at("projectName") }, { "specVersion", spec_version }, { "files", names } };
	files.insert(files.begin(), { snapshot_manifest, stable_json(manifest) });
	return files;
}

std::optional<Manifest> parse_manifest(const std::string* text) {
	//JSON.parse は先頭の BOM を受けないが js_parse_body は捨てて読むので、先に JSON.parse と同じ判定をする
	if (!text || json::v8_json_error(*text)) return std::nullopt;
	const auto value = json::js_parse_body(*text);
	if (!value || !value->is_object()) return std::nullopt;
	const auto has = [&](const char* key, bool (Json::*is)() const noexcept) {
		const auto it = value->find(key);
		return it != value->end() && ((*it).*is)();
	};
	if (!has("format", &Json::is_number) || !has("project", &Json::is_string) || !has("specVersion", &Json::is_string) || !has("files", &Json::is_array)) {
		return std::nullopt;
	}
	Manifest manifest{ value->at("specVersion").get<std::string>(), {} };
	for (const Json& file : value->at("files")) {
		if (!file.is_string()) return std::nullopt;
		manifest.files.push_back(file.get<std::string>());
	}
	return manifest;
}

Json compare_snapshot(const std::vector<SnapshotFile>& current, const std::map<std::string, std::string>& branch) {
	const auto reply = [](const char* state, Json version, Json files) {
		return Json{ { "state", state }, { "branchSpecVersion", std::move(version) }, { "files", std::move(files) } };
	};
	if (branch.empty()) return reply("none", nullptr, Json::array());
	const auto text = branch.find(snapshot_manifest);
	const auto manifest = parse_manifest(text == branch.end() ? nullptr : &text->second);
	if (!manifest) return reply("invalid", nullptr, Json::array());
	std::set<std::string> generated(manifest->files.begin(), manifest->files.end());
	generated.insert(snapshot_manifest);
	Json files = Json::array();
	bool same = true;
	std::set<std::string> ours;
	const auto add = [&](const std::string& path, const char* status) {
		files.push_back(Json{ { "path", path }, { "status", status } });
		same = same && std::string_view(status) == "same";
	};
	for (const SnapshotFile& file : current) {
		ours.insert(file.path);
		const auto theirs = branch.find(file.path);
		add(file.path, theirs == branch.end() ? "missing_in_branch" : theirs->second == file.content ? "same" : "changed");
	}
	//人が置いたファイル (manifest に無い) は比べない
	std::vector<std::string> paths;
	for (const auto& [path, content] : branch) paths.push_back(path);
	std::sort(paths.begin(), paths.end(), lapilli::text::JsLess());
	for (const std::string& path : paths) {
		if (!ours.contains(path) && generated.contains(path)) add(path, "only_in_branch");
	}
	return reply(same ? "same" : "differs", manifest->spec_version, std::move(files));
}

}
