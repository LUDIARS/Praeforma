// Domain: native-server
#include "pf/routes/route_util.hpp"

#include <algorithm>
#include <stdexcept>

#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::http::AppError;

Json parse_body(const portus::RequestContext& ctx, const zod::Schema& schema, const std::string& code) {
	const auto body = http::request_json(ctx);
	const Json null_body(nullptr);
	const zod::Result r = zod::safe_parse(schema, body ? &*body : &null_body);
	if (!r.success()) throw AppError::bad_request(code, r.flatten());
	return *r.data;
}

const Json* field(const Json& data, const char* key) {
	const auto it = data.find(key);
	return it == data.end() ? nullptr : &*it;
}

bool has_role(const std::vector<std::string>& roles, const std::string& role) {
	return std::find(roles.begin(), roles.end(), role) != roles.end();
}

void require_edit(const std::string& role, const std::vector<std::string>& allowed) {
	if (!has_role(allowed, role)) throw AppError::forbidden("role_required");
}

void require_live_project(db::Connection& db, const std::string& pid) {
	auto stmt = db.prepare("SELECT \"id\" FROM \"projects\" WHERE (\"projects\".\"id\" = ? AND \"projects\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(pid, 1);
	if (!stmt.first([](const db::Row&) { return true; })) throw AppError::not_found("project_not_found");
}

bool in_project(db::Connection& db, const std::string& table, const std::string& pid, const std::string& id) {
	auto stmt = db.prepare("SELECT 1 FROM \"" + table + "\" WHERE \"id\" = ? AND \"project_id\" = ? LIMIT ?");
	stmt.bind_all(id, pid, 1);
	return stmt.first([](const db::Row&) { return true; }).has_value();
}

void lock_row(db::Connection& db, const std::string& table, const std::string& id) {
	auto stmt = db.prepare("SELECT 1 FROM \"" + table + "\" WHERE \"id\" = ? FOR NO KEY UPDATE");
	stmt.bind_text(1, id);
	stmt.run();
}

bool has_duplicate(std::vector<std::string> values) {
	std::ranges::sort(values);
	return std::ranges::adjacent_find(values) != values.end();
}

void enforce_body_limit(const portus::RequestContext& ctx, std::size_t max_size) {
	if (ctx.body.size() > max_size) throw std::runtime_error("Payload Too Large");
}

}
