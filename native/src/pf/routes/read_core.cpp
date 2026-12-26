// Domain: spec-authoring
#include "pf/routes/read_core.hpp"

#include <algorithm>
#include <cmath>
#include <concepts>

#include "lapilli/text.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/text/js_lower.hpp"
#include "pf/text/js_nfkc.hpp"
#include "pf/text/js_space.hpp"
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
	requires std::invocable<F&, Connection&, const std::string&>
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

//shared/project-index.ts の normalize: NFKC にして小文字
std::string index_normalize(std::string_view text) { return text::js_to_lower(text::js_nfkc(text)); }

std::size_t column_index(const db::Table& table, std::string_view key) {
	for (std::size_t i = 0; i < table.columns.size(); ++i)
		if (table.columns[i].key == key) return i;
	throw std::logic_error("no column " + std::string(key));
}

std::string json_text(const Json& value) { return value.is_string() ? value.get<std::string>() : std::string(); }

//絞り込みに当たる全体の件数 (ページを最後まで読む側が、終わりを見分けるため)
int count_rows(Connection& db, const db::Table& table, const std::string& where, std::initializer_list<std::string> values) {
	auto stmt = db.prepare("SELECT count(*)::int FROM \"" + table.name + "\" " + where);
	int i = 1;
	for (const auto& value : values) stmt.bind_text(i++, value);
	return stmt.first([](const db::Row& row) { return checked_narrow<int>(row.int64(0)); }).value_or(0);
}

//projects.ts: GET / (自分が member の project。サービスにはすべて)
Reply list_projects(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	const Page page = parse_pagination(ctx);
	Connection& db = *lease;
	const Identity& id = current_identity();
	//サービスはメンバーの表を見ずに、すべての project を読む
	auto members = db.prepare(id.service ? "SELECT \"id\" FROM \"projects\" WHERE \"deleted_at\" IS NULL"
										 : "SELECT \"project_id\" FROM \"project_members\" WHERE \"project_members\".\"user_id\" = ?");
	if (!id.service) members.bind_all(id.user_id);
	std::vector<std::string> ids;
	members.for_each([&](const db::Row& row) { ids.emplace_back(row.text(0)); });
	const auto respond = [&](Json items, std::size_t total, Json teams) {
		Json body = Json::object();
		body["items"] = std::move(items);
		body["total"] = total;
		body["teams"] = std::move(teams);
		body["limit"] = page.limit;
		body["offset"] = page.offset;
		return json_reply(body);
	};
	if (ids.empty()) return respond(Json::array(), 0, Json::array());

	const db::Table& table = tables::projects();
	std::string in;
	for (std::size_t i = 0; i < ids.size(); ++i) in += i == 0 ? "?" : ", ?";
	auto stmt = db.prepare(sql(table, "WHERE (\"id\" IN (" + in + ") AND \"deleted_at\" IS NULL) ORDER BY \"updated_at\" DESC, \"id\" DESC"));
	for (std::size_t i = 0; i < ids.size(); ++i) stmt.bind_text(static_cast<int>(i + 1), ids[i]);
	struct Item {
		Json row;
		double updated_ms;	//new Date(updatedAt).getTime() || 0
		std::optional<std::int64_t> git_ms;
	};
	std::vector<Item> items;
	const std::size_t updated = column_index(table, "updatedAt");
	stmt.for_each([&](const db::Row& row) {
		const auto ms = row.is_null(static_cast<int>(updated)) ? std::nullopt : db::v8_date_from_pg_timestamptz(row.text(static_cast<int>(updated)));
		items.push_back({ db::read_row(row, table), ms.value_or(0), std::nullopt });
	});

	//最近 git 更新があったプロジェクトを頭に (リポジトリが無ければ Pf 上の更新順)
	if (app.git_activity) {
		std::vector<git::Project> projects;
		for (const Item& item : items) {
			const Json& repo = item.row.at("anatomiaRepo");
			projects.push_back({ json_text(item.row.at("id")), json_text(item.row.at("name")),
				repo.is_string() ? std::optional<std::string>(repo.get<std::string>()) : std::nullopt });
		}
		const auto activity = app.git_activity->lookup(projects);
		for (Item& item : items) {
			const auto found = activity.find(json_text(item.row.at("id")));
			if (found != activity.end()) item.git_ms = found->second;
		}
	}
	//sortProjectsByActivity (Array.prototype.sort は安定)
	std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
		const double git_a = a.git_ms ? static_cast<double>(*a.git_ms) : 0, git_b = b.git_ms ? static_cast<double>(*b.git_ms) : 0;
		if (git_b - git_a != 0) return git_b - git_a < 0;
		if (b.updated_ms - a.updated_ms != 0) return b.updated_ms - a.updated_ms < 0;
		//a.id < b.id ? 1 : a.id > b.id ? -1 : 0
		return lapilli::text::js_compare(json_text(a.row.at("id")), json_text(b.row.at("id"))) > 0;
	});
	for (Item& item : items) {
		item.row["gitUpdatedAt"] = item.git_ms ? Json(db::iso_from_ms(*item.git_ms)) : Json(nullptr);
	}

	//filterProjects (shared/project-index.ts)
	const std::string query = query_param(ctx, "q");
	const std::string team = query_param(ctx, "team");
	const std::vector<std::string> words = text::js_split_whitespace(index_normalize(lapilli::text::js_trim(query)));
	std::vector<const Item*> filtered;
	for (const Item& item : items) {
		const std::string org = json_text(item.row.at("orgId"));
		if (!team.empty() && org != team) continue;
		const Json& description = item.row.at("description");
		const std::string haystack = index_normalize(json_text(item.row.at("name")) + "\n" + json_text(description) + "\n" + org);
		if (std::all_of(words.begin(), words.end(), [&](const std::string& word) { return haystack.find(word) != std::string::npos; }))
			filtered.push_back(&item);
	}
	//[...new Set(orgId)].sort() (UTF-16 の単位で比べる)
	std::vector<std::string> team_list;
	for (const Item& item : items) team_list.push_back(json_text(item.row.at("orgId")));
	//文字列を動かさずに並べる (並べ替えの中の移動を静的解析が移動後の使用と読むため)
	std::vector<const std::string*> team_order;
	for (const std::string& t : team_list) team_order.push_back(&t);
	std::sort(team_order.begin(), team_order.end(),
		[](const std::string* a, const std::string* b) { return lapilli::text::js_compare(*a, *b) < 0; });
	Json teams = Json::array();
	const std::string* previous = nullptr;
	for (const std::string* t : team_order) {
		if (previous && *previous == *t) continue;
		teams.push_back(*t);
		previous = t;
	}

	//filtered.slice(offset, offset + limit)
	const double size = static_cast<double>(filtered.size());
	const double start = std::min(std::trunc(page.offset), size);
	const double end = std::min(std::trunc(page.offset + page.limit), size);
	Json out = Json::array();
	//offset は 0 以上 (parse_pagination)。添字は整数で回す
	const auto first = static_cast<std::size_t>(start);
	const auto last = static_cast<std::size_t>(std::max(start, end));
	for (std::size_t i = first; i < last; ++i) out.push_back(filtered[i]->row);
	return respond(std::move(out), filtered.size(), std::move(teams));
}

}

std::vector<portus::RouteDef> read_core_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string base = "/api/projects/{pid}";

	r.emplace_back("GET", "/api/auth/me", [](RequestContext&) -> Reply {
		const Identity& id = current_identity();
		Json body = Json::object();
		body["userId"] = id.user_id;
		body["displayName"] = id.display_name ? Json(*id.display_name) : Json(nullptr);
		body["role"] = id.role;
		body["projectKey"] = id.project_key ? Json(*id.project_key) : Json(nullptr);
		return json_reply(body);
	});

	r.emplace_back("GET", "/api/projects", [&app](RequestContext& ctx) -> Reply { return list_projects(app, ctx); });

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
			auto stmt = db.prepare(sql(tables::objects(), where + " ORDER BY \"label\" ASC, \"id\" ASC LIMIT ? OFFSET ?"));
			int i = 1;
			stmt.bind_text(i++, pid);
			if (!domain.empty()) stmt.bind_text(i++, domain);
			bind_number(stmt, i++, page.limit);
			bind_number(stmt, i++, page.offset);
			Json body = Json::object();
			body["items"] = all_rows(stmt, tables::objects());
			body["total"] = domain.empty() ? count_rows(db, tables::objects(), where, { pid }) : count_rows(db, tables::objects(), where, { pid, domain });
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

	//layouts.ts: GET /:lid (別 project の layout は 404。削除済みでも返す)
	r.emplace_back("GET", base + "/layouts/{lid}", [&app](RequestContext& ctx) -> Reply {
		return with_project(app, ctx, [&ctx](Connection& db, const std::string& pid) {
			const std::string lid = path_param(ctx, "lid");
			auto stmt = db.prepare(sql(tables::layouts(), "WHERE (\"id\" = ? AND \"project_id\" = ?) LIMIT ?"));
			stmt.bind_all(lid, pid, 1);
			const auto layout = first_row(stmt, tables::layouts());
			if (!layout) throw AppError::not_found();
			auto placements = db.prepare(sql(tables::layout_objects(), "WHERE \"layout_id\" = ? ORDER BY \"ordinal\" ASC"));
			placements.bind_all(lid);
			auto cams = db.prepare(sql(tables::cameras(), "WHERE \"layout_id\" = ? ORDER BY \"name\" ASC"));
			cams.bind_all(lid);
			Json body = Json::object();
			body["layout"] = *layout;
			body["layout_objects"] = all_rows(placements, tables::layout_objects());
			body["cameras"] = all_rows(cams, tables::cameras());
			return json_reply(body);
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
			auto stmt = db.prepare(sql(tables::specs(), where + " ORDER BY \"updated_at\" DESC, \"id\" DESC LIMIT ? OFFSET ?"));
			int i = 1;
			stmt.bind_text(i++, pid);
			if (!status.empty()) stmt.bind_text(i++, status);
			bind_number(stmt, i++, page.limit);
			bind_number(stmt, i++, page.offset);
			Json body = Json::object();
			body["items"] = all_rows(stmt, tables::specs());
			body["total"] = status.empty() ? count_rows(db, tables::specs(), where, { pid }) : count_rows(db, tables::specs(), where, { pid, status });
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
