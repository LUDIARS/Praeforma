#include "pf/routes/read_core.hpp"

#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/text/spec_terms.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::db::Connection;
using pf::db::Statement;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;
namespace tables = pf::db;

namespace {

//stmt の全行を Drizzle の行オブジェクトの配列にする
Json all_rows(Statement& stmt, const db::Table& table) {
	Json items = Json::array();
	stmt.for_each([&](const db::Row& row) { items.push_back(db::read_row(row, table)); });
	return items;
}

std::optional<Json> first_row(Statement& stmt, const db::Table& table) {
	return stmt.first([&](const db::Row& row) { return db::read_row(row, table); });
}

std::string sql(const db::Table& table, const std::string& rest) {
	return db::select_from(table) + " " + rest;
}

//requireAuth + requireRole(ALL_ROLES) を通したうえで handler を呼ぶ
template <class F>
Reply with_project(const AppContext& app, RequestContext& ctx, F&& handler) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, all_roles());
	return handler(*lease, pid);
}

//routes/domains.ts の resolveInheritedAttrs: 親をたどって required_attrs をマージ (子が上書き、最大 16 段)
Json resolve_inherited_attrs(Connection& db, const std::string& domain_id) {
	std::vector<std::string> seen;
	std::vector<Json> chain;
	std::optional<std::string> cursor = domain_id;
	auto stmt = db.prepare(sql(tables::domains(), "WHERE \"id\" = ? LIMIT ?"));
	while (cursor && !cursor->empty() && std::find(seen.begin(), seen.end(), *cursor) == seen.end() && chain.size() < 16) {
		seen.push_back(*cursor);
		stmt.reset();
		stmt.bind_all(*cursor, 1);
		const auto row = first_row(stmt, tables::domains());
		if (!row) break;
		chain.push_back(row->at("requiredAttrs"));
		const Json& parent = row->at("parentId");
		cursor = parent.is_string() ? std::optional<std::string>(parent.get<std::string>()) : std::nullopt;
	}
	//Map の挙動: 最初に入ったキーの位置を保ったまま値だけ子で置き換える
	Json merged = Json::object();
	for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
		if (!it->is_array()) continue;
		for (const Json& attr : *it) {
			const Json* name = attr.is_object() && attr.contains("name") ? &attr.at("name") : nullptr;
			//Map のキーは name の値そのもの。文字列以外の name は JSON で区別できるよう dump で鍵にする
			const std::string key = name ? name->dump() : "undefined";
			merged[key] = attr;
		}
	}
	Json out = Json::array();
	for (auto& [key, value] : merged.items()) out.push_back(value);
	return out;
}

}

std::vector<portus::RouteDef> read_core_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string base = "/api/projects/{pid}";

	r.emplace_back("GET", "/api/auth/me", [](RequestContext&) -> Reply {
		const Identity& id = local_identity();
		Json body = Json::object();
		body["userId"] = id.user_id;
		body["displayName"] = id.display_name;
		body["role"] = id.role;
		body["projectKey"] = nullptr;
		return json_reply(body);
	});

	//projects.ts: GET /:pid
	r.emplace_back("GET", base, [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [](Connection& db, const std::string& pid) {
			auto stmt = db.prepare(sql(tables::projects(), "WHERE \"id\" = ? LIMIT ?"));
			stmt.bind_all(pid, 1);
			const auto row = first_row(stmt, tables::projects());
			if (!row) throw AppError::not_found();
			return json_reply(Json{ { "project", *row } });
		});
	});

	//projects.ts: GET /:pid/members
	r.emplace_back("GET", base + "/members", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [](Connection& db, const std::string& pid) {
			auto stmt = db.prepare(sql(tables::project_members(), "WHERE \"project_id\" = ?"));
			stmt.bind_all(pid);
			return json_reply(Json{ { "items", all_rows(stmt, tables::project_members()) } });
		});
	});

	//domains.ts
	r.emplace_back("GET", base + "/domains", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [](Connection& db, const std::string& pid) {
			auto stmt = db.prepare(sql(tables::domains(), "WHERE \"project_id\" = ? ORDER BY \"name\" ASC"));
			stmt.bind_all(pid);
			return json_reply(Json{ { "items", all_rows(stmt, tables::domains()) } });
		});
	});
	r.emplace_back("GET", base + "/domains/{did}", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [&ctx](Connection& db, const std::string& pid) {
			const std::string did = path_param(ctx, "did");
			auto stmt = db.prepare(sql(tables::domains(), "WHERE (\"id\" = ? AND \"project_id\" = ?) LIMIT ?"));
			stmt.bind_all(did, pid, 1);
			const auto row = first_row(stmt, tables::domains());
			if (!row) throw AppError::not_found();
			Json body = Json::object();
			body["domain"] = *row;
			body["resolved_required_attrs"] = resolve_inherited_attrs(db, did);
			return json_reply(body);
		});
	});

	//objects.ts
	r.emplace_back("GET", base + "/objects", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [&ctx](Connection& db, const std::string& pid) {
			const Page page = parse_pagination(ctx);
			const std::string domain = query_param(ctx, "domain");
			const std::string where = domain.empty()
				? "WHERE (\"project_id\" = ? AND \"deleted_at\" IS NULL)"
				: "WHERE (\"project_id\" = ? AND \"deleted_at\" IS NULL AND \"domain_id\" = ?)";
			auto stmt = db.prepare(sql(tables::objects(), where + " ORDER BY \"label\" ASC LIMIT ? OFFSET ?"));
			int i = 1;
			stmt.bind_text(i++, pid);
			if (!domain.empty()) stmt.bind_text(i++, domain);
			bind_number(stmt, i++, page.limit);
			bind_number(stmt, i++, page.offset);
			Json body = Json::object();
			body["items"] = all_rows(stmt, tables::objects());
			body["limit"] = page.limit;
			body["offset"] = page.offset;
			return json_reply(body);
		});
	});
	r.emplace_back("GET", base + "/objects/{oid}", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [&ctx](Connection& db, const std::string& pid) {
			const std::string oid = path_param(ctx, "oid");
			auto stmt = db.prepare(sql(tables::objects(), "WHERE (\"id\" = ? AND \"project_id\" = ? AND \"deleted_at\" IS NULL) LIMIT ?"));
			stmt.bind_all(oid, pid, 1);
			const auto row = first_row(stmt, tables::objects());
			if (!row) throw AppError::not_found();
			auto attrs = db.prepare(sql(tables::object_attrs(), "WHERE \"object_id\" = ?"));
			attrs.bind_all(oid);
			Json body = Json::object();
			body["object"] = *row;
			body["attrs"] = all_rows(attrs, tables::object_attrs());
			return json_reply(body);
		});
	});

	//layouts.ts
	r.emplace_back("GET", base + "/layouts", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [](Connection& db, const std::string& pid) {
			auto stmt = db.prepare(sql(tables::layouts(), "WHERE (\"project_id\" = ? AND \"deleted_at\" IS NULL) ORDER BY \"name\" ASC"));
			stmt.bind_all(pid);
			return json_reply(Json{ { "items", all_rows(stmt, tables::layouts()) } });
		});
	});

	//transitions.ts
	r.emplace_back("GET", base + "/transitions", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [&ctx](Connection& db, const std::string& pid) {
			const std::string from = query_param(ctx, "from_layout_id");
			auto stmt = db.prepare(sql(tables::transitions(), from.empty()
				? "WHERE \"project_id\" = ? ORDER BY \"ordinal\" ASC"
				: "WHERE (\"project_id\" = ? AND \"from_layout_id\" = ?) ORDER BY \"ordinal\" ASC"));
			stmt.bind_text(1, pid);
			if (!from.empty()) stmt.bind_text(2, from);
			return json_reply(Json{ { "items", all_rows(stmt, tables::transitions()) } });
		});
	});
	r.emplace_back("GET", base + "/transitions/{tid}", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [&ctx](Connection& db, const std::string& pid) {
			auto stmt = db.prepare(sql(tables::transitions(), "WHERE (\"id\" = ? AND \"project_id\" = ?) LIMIT ?"));
			stmt.bind_all(path_param(ctx, "tid"), pid, 1);
			const auto row = first_row(stmt, tables::transitions());
			if (!row) throw AppError::not_found();
			return json_reply(Json{ { "transition", *row } });
		});
	});

	//specs.ts: 一覧と詳細
	r.emplace_back("GET", base + "/specs", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [&ctx](Connection& db, const std::string& pid) {
			const Page page = parse_pagination(ctx);
			const std::string status = query_param(ctx, "status");
			const std::string where = status.empty()
				? "WHERE (\"project_id\" = ? AND \"deleted_at\" IS NULL)"
				: "WHERE (\"project_id\" = ? AND \"deleted_at\" IS NULL AND \"status\" = ?)";
			auto stmt = db.prepare(sql(tables::specs(), where + " ORDER BY \"updated_at\" DESC LIMIT ? OFFSET ?"));
			int i = 1;
			stmt.bind_text(i++, pid);
			if (!status.empty()) stmt.bind_text(i++, status);
			bind_number(stmt, i++, page.limit);
			bind_number(stmt, i++, page.offset);
			Json body = Json::object();
			body["items"] = all_rows(stmt, tables::specs());
			body["limit"] = page.limit;
			body["offset"] = page.offset;
			return json_reply(body);
		});
	});

	r.emplace_back("GET", base + "/specs/{sid}", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [&ctx](Connection& db, const std::string& pid) {
			const std::string sid = path_param(ctx, "sid");
			auto stmt = db.prepare(sql(tables::specs(), "WHERE (\"id\" = ? AND \"project_id\" = ? AND \"deleted_at\" IS NULL) LIMIT ?"));
			stmt.bind_all(sid, pid, 1);
			const auto row = first_row(stmt, tables::specs());
			if (!row) throw AppError::not_found();
			auto targets = db.prepare(sql(tables::spec_targets(), "WHERE \"spec_id\" = ?"));
			targets.bind_text(1, sid);
			auto acceptance = db.prepare(sql(tables::spec_acceptance(), "WHERE \"spec_id\" = ? ORDER BY \"ordinal\" ASC"));
			acceptance.bind_text(1, sid);
			Json body = Json::object();
			body["spec"] = *row;
			body["targets"] = all_rows(targets, tables::spec_targets());
			body["acceptance"] = all_rows(acceptance, tables::spec_acceptance());
			//未定義の箇所・単位や期間の食い違いを未解決事項として返す (値は補わない)
			body["term_issues"] = text::spec_term_issues(row->at("measurements"), row->at("contracts"));
			return json_reply(body);
		});
	});

	return r;
}

}
