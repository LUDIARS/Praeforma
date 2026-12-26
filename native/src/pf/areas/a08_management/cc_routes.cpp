// Domain: management-events
#include "pf/areas/a08_management/cc_routes.hpp"

#include <cstdio>
#include <map>
#include <memory>
#include <set>

#include "lapilli/text.hpp"
#include "pf/areas/a08_management/cc_delegation.hpp"
#include "pf/areas/a08_management/spec_slice.hpp"
#include "pf/db/rows.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/export.hpp"
#include "pf/routes/project_rows.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::management {

using namespace pf::http;
using lapilli::Json;
using portus::Reply;
using portus::RequestContext;

namespace {

const std::vector<std::string>& edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner" };
	return roles;
}

const zod::Schema& send_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "target_kind", enum_({ "spec", "layout", "transition" }) },
		{ "target_id", string()->min(1) },
		{ "note", optional(string()->max(4000)) },
	});
	return *schema;
}

Json project_links(db::Connection& db, const std::string& pid) {
	return routes::project_rows(db, db::cc_links(), pid, "\"cc_links\".\"project_id\" = ? ORDER BY \"cc_links\".\"created_at\" desc");
}

std::string text_or(const Json& value, const char* fallback) { return value.is_null() ? fallback : value.get<std::string>(); }

Reply status(const AppContext& app, const CcOptions& options, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, all_roles());
	Json body = Json::object();
	body["configured"] = options.configured() || app.concordia;
	//サービス間の接続では、テンプレートを使わない
	body["template"] = options.call_template && !app.concordia ? Json(*options.call_template) : Json(nullptr);
	body["links"] = project_links(*lease, pid);
	return json_reply(body);
}

struct Outgoing {
	std::string target_kind;
	std::string target_id;
	std::string title;
	Json args;
	std::string head, section, spec_url;	//依頼文の頭、対象の節、全体の仕様書
};

//送る内容を DB から作る
Outgoing prepare_send(db::Connection& db, const std::string& public_url, const std::string& pid, const Json& data) {
	const Json projects = routes::project_rows(db, db::projects(), pid, "\"projects\".\"id\" = ? LIMIT 1");
	if (projects.empty()) throw AppError::not_found("project_not_found");
	const Json& project = projects.at(0);
	Outgoing out{ data.at("target_kind").get<std::string>(), data.at("target_id").get<std::string>(), {}, {}, {}, {}, {} };
	const Json model = routes::load_export_model(db, pid);
	const auto slice = slice_spec_for_target(model, out.target_kind, out.target_id);
	if (!slice) throw AppError::not_found("target_not_found");
	if (!slice->anatomia_domain || slice->anatomia_domain->empty()) throw AppError::bad_request("anatomia_domain_required");

	const std::string name = project.at("name").get<std::string>();
	const std::string target = out.target_kind + ":" + out.target_id;
	const Json* note = routes::field(data, "note");
	out.title = "Praeforma 実装依頼: " + slice->title;
	out.head = "# " + out.title
		+ "\n- project: " + name
		+ "\n- anatomia_repo: " + text_or(project.at("anatomiaRepo"), "-")
		+ "\n- anatomia_domain: " + *slice->anatomia_domain
		+ "\n- target: " + target
		+ (note && !note->get<std::string>().empty() ? "\n- note: " + note->get<std::string>() : "")
		+ "\n実装前に Anatomia supply → 実装 → verify を回すこと。 ドメインは上記 anatomia_domain に属させる。";
	out.section = slice->markdown;
	out.spec_url = public_url + "/api/projects/" + pid + "/export/spec.md";
	out.args = Json{ { "project", name }, { "anatomia_repo", text_or(project.at("anatomiaRepo"), "") },
		{ "anatomia_domain", *slice->anatomia_domain }, { "target", target } };
	return out;
}

//Concordia の登録を探す名前。project の名前と、無ければリポジトリの名前 (owner/repo の後ろ)
std::vector<std::string> project_names(const Json& args) {
	std::vector<std::string> names{ args.at("project").get<std::string>() };
	const std::string repo = args.at("anatomia_repo").get<std::string>();
	if (std::string name = repo.substr(repo.rfind('/') + 1); !name.empty() && name != names.front()) names.push_back(std::move(name));
	return names;
}

CcInvocation deliver(const AppContext& app, const CcOptions& options, const Outgoing& out, const std::string& link_id) {
	const std::string whole = out.head + "\n\n" + out.section + "\n\n---\n全体仕様書 (参考): " + out.spec_url;
	if (!app.concordia) return invoke_delegation(options, out.args, whole);
	//全体の仕様書を認証なしで読めるのは個人用モードだけ。ほかでは、切ると続きを読めないので、長ければ断る
	const auto delegation = submit_delegation(*app.concordia, { .request_key = "cc-link:" + link_id, .projects = project_names(out.args), .title = out.title,
		.body = app.config.local_mode ? fit_delegation_body(out.head, out.section, out.spec_url) : whole,
		.reference = lapilli::text::js_slice(out.target_kind + ":" + out.target_id, 0, 256) });
	return { delegation.id, std::nullopt };
}

Reply send(const AppContext& app, const CcOptions& options, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid");
	Outgoing out;
	{
		auto lease = open_db(app);
		require_role(*lease, pid, edit_roles());
		if (!options.configured() && !app.concordia) throw AppError("cc_unconfigured", 503);
		out = prepare_send(*lease, app.config.public_url, pid, routes::parse_body(ctx, send_schema(), "bad_body"));
	}
	//Cc の応答を待つ間 (最大 30 秒) は DB の接続を持たない
	const std::string id = new_ulid();
	const CcInvocation run = deliver(app, options, out, id);

	auto lease = open_db(app);
	db::Connection& db = *lease;
	auto insert = db.prepare("INSERT INTO \"cc_links\" (\"id\", \"project_id\", \"target_kind\", \"target_id\", \"cc_kind\", \"cc_id\", \"status\") "
		"VALUES (?, ?, ?, ?, ?, ?, ?)");
	insert.bind_all(id, pid, out.target_kind, out.target_id, "delegation_run", run.run_id, "queued");
	insert.run();
	const Json prompt_file_path = run.prompt_file_path ? Json(*run.prompt_file_path) : Json(nullptr);
	record_audit(db, { pid, "cc.send", out.target_kind, out.target_id, Json{ { "run_id", run.run_id }, { "prompt_file_path", prompt_file_path } } });
	Json body = Json::object();
	const Json rows = routes::project_rows(db, db::cc_links(), id, "\"cc_links\".\"id\" = ? LIMIT 1");
	if (!rows.empty()) body["link"] = rows.at(0);
	body["prompt_file_path"] = prompt_file_path;
	return json_reply(body, 201);
}

Reply sync(const AppContext& app, const CcOptions& options, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid");
	{
		auto lease = open_db(app);
		require_role(*lease, pid, all_roles());
	}
	if (!options.configured() && !app.concordia) throw AppError("cc_unconfigured", 503);
	const int updated = sync_cc_links(app, options, pid);
	auto lease = open_db(app);
	Json body = Json::object();
	body["updated"] = updated;
	body["links"] = project_links(*lease, pid);
	return json_reply(body);
}

}

int sync_cc_links(const AppContext& app, const CcOptions& options, const std::optional<std::string>& pid, const portus::FetchCancelFlag& cancel) {
	if ((!options.configured() && !app.concordia) || !app.db.ok) return 0;
	struct Link {
		std::string id, cc_id, status;
	};
	std::vector<Link> links;
	{
		auto lease = open_db(app);
		auto stmt = lease->prepare(std::string("SELECT \"id\", \"cc_id\", \"status\" FROM \"cc_links\" WHERE ")
			+ (pid ? "(\"cc_links\".\"project_id\" = ? AND \"cc_links\".\"cc_kind\" = ?)" : "\"cc_links\".\"cc_kind\" = ?"));
		if (pid) stmt.bind_all(*pid, "delegation_run");
		else stmt.bind_all("delegation_run");
		stmt.for_each([&](const db::Row& row) { links.push_back({ std::string(row.text(0)), std::string(row.text(1)), std::string(row.text(2)) }); });
	}
	std::erase_if(links, [](const Link& link) { return link.status == "done" || link.status == "failed"; });
	std::map<std::string, std::string> delegations;
	if (app.concordia && !links.empty()) {
		std::set<std::string> ids;
		for (const Link& link : links) ids.insert(link.cc_id);
		try {
			delegations = read_delegations(*app.concordia, { ids.begin(), ids.end() });
		} catch (const std::exception& e) {
			std::fprintf(stderr, "[cc] sync failed: %s\n", e.what());
			return 0;
		}
	}
	int updated = 0;
	for (const Link& link : links) {
		if (cancel && *cancel) break;
		const auto delegation = delegations.find(link.cc_id);
		//接続を切り替える前に HTTP で出した依頼は、HTTP の設定が残っている間、そちらで読む
		if (delegation == delegations.end() && !options.configured()) continue;
		try {
			const std::string next = delegation != delegations.end() ? delegation->second : fetch_run_status(options, link.cc_id, cancel);
			const std::string now = now_timestamp();
			auto lease = open_db(app);
			auto update = lease->prepare("UPDATE \"cc_links\" SET \"status\" = ?, \"last_synced_at\" = ?, \"updated_at\" = ? WHERE \"cc_links\".\"id\" = ?");
			update.bind_all(next, now, now, link.id);
			update.run();
			++updated;
		} catch (const std::exception& e) {
			if (cancel && *cancel) break;
			std::fprintf(stderr, "[cc] sync failed for %s: %s\n", link.cc_id.c_str(), e.what());
		}
	}
	return updated;
}

std::vector<portus::RouteDef> cc_routes(const AppContext& app) {
	const auto options = std::make_shared<const CcOptions>(load_cc_options());
	const std::string base = "/api/projects/{pid}/cc";
	std::vector<portus::RouteDef> routes;
	routes.emplace_back("GET", base + "/status", [&app, options](RequestContext& ctx) { return status(app, *options, ctx); });
	routes.emplace_back("POST", base + "/send", [&app, options](RequestContext& ctx) { return send(app, *options, ctx); });
	routes.emplace_back("POST", base + "/sync", [&app, options](RequestContext& ctx) { return sync(app, *options, ctx); });
	return routes;
}

}
