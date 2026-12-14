#include "pf/http/api.hpp"

#include <algorithm>
#include <cmath>

#include "lapilli/js_math.hpp"
#include "pf/http/app_error.hpp"

namespace pf::http {

const Identity& local_identity() {
	static const Identity id{ "local-reviewer", "owner", "Local Reviewer" };
	return id;
}

portus::Reply json_reply(const lapilli::Json& body, int status) {
	return portus::Reply(status, lapilli::json::stringify(body), { { "content-type", "application/json" } });
}

db::Pool::Lease open_db(const AppContext& app) {
	if (!app.db.ok || !app.pool) throw AppError::internal("db_unavailable");
	return app.pool->acquire();
}

const std::vector<std::string>& all_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer", "programmer", "reviewer", "viewer" };
	return roles;
}

std::string require_role(db::Connection& db, const std::string& project_id, const std::vector<std::string>& allowed) {
	if (project_id.empty()) throw AppError::bad_request("project_id missing in path");
	auto stmt = db.prepare("SELECT \"role\" FROM \"project_members\" WHERE \"project_id\" = ? AND \"user_id\" = ? LIMIT ?");
	stmt.bind_all(project_id, local_identity().user_id, 1);
	const auto role = stmt.first([](const db::Row& row) { return row.optional_text(0); });
	if (!role || !*role || std::find(allowed.begin(), allowed.end(), **role) == allowed.end()) {
		throw AppError::forbidden("role_required");
	}
	return **role;
}

std::string query_param(const portus::RequestContext& ctx, std::string_view name) {
	//ctx.query はパス変数も持つ (同名ならパス変数が勝つ)。呼び出し側はパス変数と違う名前だけを引く
	return ctx.query.at(name).as_string();
}

std::string path_param(const portus::RequestContext& ctx, std::string_view name) {
	return ctx.params.at(name).as_string();
}

Page parse_pagination(const portus::RequestContext& ctx) {
	constexpr double default_limit = 50, max_limit = 200;
	const std::string raw_limit = query_param(ctx, "limit");
	const std::string raw_offset = query_param(ctx, "offset");
	Page page;
	page.limit = raw_limit.empty() ? default_limit : lapilli::js_math::js_min(lapilli::js_math::js_to_number(raw_limit), max_limit);
	page.offset = raw_offset.empty() ? 0 : lapilli::js_math::js_to_number(raw_offset);
	if (!std::isfinite(page.limit) || page.limit <= 0) throw AppError::bad_request("invalid_limit");
	if (!std::isfinite(page.offset) || page.offset < 0) throw AppError::bad_request("invalid_offset");
	return page;
}

void bind_number(db::Statement& stmt, int index, double value) { stmt.bind_number(index, value); }

}
