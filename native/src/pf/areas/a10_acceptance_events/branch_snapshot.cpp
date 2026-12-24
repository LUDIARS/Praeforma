// Domain: acceptance-tracking
#include "pf/areas/a10_acceptance_events/branch_snapshot.hpp"

#include <filesystem>
#include <optional>
#include <string>

#include "lapilli/text.hpp"
#include "pf/areas/a10_acceptance_events/snapshot_files.hpp"
#include "pf/areas/a10_acceptance_events/snapshot_git.hpp"
#include "pf/config.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/git/activity.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/export.hpp"
#include "pf/routes/fragment_core.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/text/js_lower.hpp"
#include "pf/zod/zod.hpp"

namespace pf::branch_snapshot {

namespace fs = std::filesystem;
using lapilli::Json;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

const zod::Schema& binding_schema() {
	using namespace zod;
	static const auto schema = object({ { "repoDir", string()->trim()->min(1)->max(255) } })->strict();
	return *schema;
}

//置き場は要求ごとに読み直す (Node 版と同じ)
std::map<std::string, fs::path> repo_dirs(const AppContext& app) {
	std::error_code ec;
	return git::list_repo_dirs(git::default_repos_root(process_env, app.repo_root ? *app.repo_root : fs::current_path(ec)));
}

std::string base_name(const fs::path& dir) {
	const std::u8string name = dir.filename().u8string();
	return lapilli::text::sanitize_utf8(std::string(name.begin(), name.end()));
}

Json load_project(Connection& db, const std::string& pid) {
	auto stmt = db.prepare(db::select_from(db::projects()) + " WHERE (\"projects\".\"id\" = ? AND \"projects\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(pid, 1);
	auto row = stmt.first([](const db::Row& r) { return db::read_row(r, db::projects()); });
	if (!row) throw AppError::not_found("project_not_found");
	return std::move(*row);
}

std::string text_or_empty(const Json& value) { return value.is_string() ? value.get<std::string>() : std::string(); }

//置き場の一覧にあるフォルダだけを対象にし、要求から任意のパスを指せないようにする
fs::path resolve_repo_dir(const AppContext& app, const Json& project) {
	const auto dirs = repo_dirs(app);
	std::optional<fs::path> bound;
	if (const std::string name = text_or_empty(project.at("repoDataDir")); !name.empty()) {
		const auto it = dirs.find(text::js_to_lower(name));
		if (it != dirs.end()) bound = it->second;
	} else {
		git::Project key{ project.at("id").get<std::string>(), project.at("name").get<std::string>(), std::nullopt };
		if (project.at("anatomiaRepo").is_string()) key.anatomia_repo = project.at("anatomiaRepo").get<std::string>();
		bound = git::repo_dir_of(key, dirs);
	}
	if (!bound) throw AppError::conflict("repo_dir_not_found");
	return *bound;
}

std::vector<SnapshotFile> current_snapshot(Connection& db, const std::string& pid) {
	const Json model = pf::routes::load_export_model(db, pid);
	const Json head = pf::routes::load_spec_head(db, pid);
	const auto number = [&](const char* key) { return lapilli::json::number_to_js_string(head.at(key).get<double>()); };
	return build_snapshot_files(model, number("major") + "." + number("minor") + "." + number("patch"));
}

Reply get_snapshot(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, all_roles());
	load_project(*lease, pid);
	Json files = Json::array();
	for (const SnapshotFile& file : current_snapshot(*lease, pid)) files.push_back(Json{ { "path", file.path }, { "content", file.content } });
	return json_reply(Json{ { "files", std::move(files) } });
}

Reply list_snapshots(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid");
	fs::path repo_dir;
	std::vector<SnapshotFile> current;
	{
		//git を待つ間は接続を返しておく
		auto lease = open_db(app);
		require_role(*lease, pid, all_roles());
		repo_dir = resolve_repo_dir(app, load_project(*lease, pid));
		current = current_snapshot(*lease, pid);
	}
	Json items = Json::array();
	for (const BranchHead& branch : list_branches(repo_dir)) {
		Json item{ { "name", branch.name }, { "commit", branch.commit }, { "updatedAt", branch.updated_at } };
		const Json comparison = compare_snapshot(current, read_snapshot_at(repo_dir, branch.commit));
		for (const auto& [key, value] : comparison.items()) item[key] = value;
		items.push_back(std::move(item));
	}
	return json_reply(Json{ { "repoDir", base_name(repo_dir) }, { "items", std::move(items) } });
}

Reply bind_repo(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	static const std::vector<std::string> owner = { "owner" };
	pf::routes::require_edit(require_role(db, pid, all_roles()), owner);
	const Json input = pf::routes::parse_body(ctx, binding_schema(), "invalid_binding");
	const std::string name = text::js_to_lower(input.at("repoDir").get<std::string>());
	const auto dirs = repo_dirs(app);
	const auto found = dirs.find(name);
	if (found == dirs.end()) throw AppError::bad_request("repo_dir_not_found");
	load_project(db, pid);
	auto update = db.prepare("UPDATE \"projects\" SET \"repo_data_dir\" = ?, \"updated_at\" = ? WHERE \"projects\".\"id\" = ?");
	update.bind_all(name, now_timestamp(), pid);
	update.run();
	return json_reply(Json{ { "repoDir", base_name(found->second) } });
}

}

std::vector<portus::RouteDef> routes(const AppContext& app) {
	const std::string base = "/api/projects/{pid}/branch-snapshot";
	std::vector<portus::RouteDef> r;
	r.emplace_back("GET", base, [&app](RequestContext& ctx) { return get_snapshot(app, ctx); });
	r.emplace_back("GET", base + "/branches", [&app](RequestContext& ctx) { return list_snapshots(app, ctx); });
	r.emplace_back("PUT", base + "/binding", [&app](RequestContext& ctx) { return bind_repo(app, ctx); });
	return r;
}

}
