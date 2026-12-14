#include "pf/http/api.hpp"

#include "pf/http/hono_query.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>

#include <openssl/rand.h>

#include "lapilli/js_math.hpp"
#include "pf/db/rows.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"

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

std::string new_ulid() {
	static constexpr char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
	const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	std::uint64_t time = static_cast<std::uint64_t>(now);
	std::string out(26, '0');
	for (int i = 9; i >= 0; --i) {
		out[static_cast<std::size_t>(i)] = kAlphabet[time % 32];
		time /= 32;
	}
	unsigned char random[16];
	if (RAND_bytes(random, sizeof random) != 1) throw std::runtime_error("random bytes unavailable");
	//ulid パッケージと同じく、乱数の 16 文字は 1 文字ごとに 0..31 を引く
	for (int i = 0; i < 16; ++i) out[static_cast<std::size_t>(10 + i)] = kAlphabet[random[i] % 32];
	return out;
}

std::string now_timestamp() {
	const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	return db::iso_from_ms(now);
}

std::optional<lapilli::Json> request_json(const portus::RequestContext& ctx) { return json::js_parse_body(ctx.body); }

void record_audit(db::Connection& db, const AuditEntry& entry) {
	try {
		auto stmt = db.prepare("INSERT INTO \"audit_log\" (\"project_id\", \"actor_user_id\", \"actor_display_name\", \"action\", "
			"\"target_kind\", \"target_id\", \"meta\", \"ip\", \"user_agent\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
		const Identity& actor = local_identity();
		stmt.bind_text(1, entry.project_id);
		stmt.bind_text(2, actor.user_id);
		stmt.bind_text(3, actor.display_name);
		stmt.bind_text(4, entry.action);
		if (entry.target_kind) stmt.bind_text(5, *entry.target_kind); else stmt.bind_null(5);
		if (entry.target_id) stmt.bind_text(6, *entry.target_id); else stmt.bind_null(6);
		stmt.bind_text(7, lapilli::json::stringify(entry.meta.value_or(lapilli::Json::object())));
		stmt.bind_null(8);
		stmt.bind_null(9);
		stmt.run();
	} catch (const std::exception& e) {
		std::fprintf(stderr, "[audit] failed to record %s: %s\n", entry.action.c_str(), e.what());
	}
}

std::string query_param(const portus::RequestContext& ctx, std::string_view name) {
	//ctx.query はボディとパス変数も混ぜ、同じキーは後勝ちなので、生のクエリを Hono と同じに読む
	return hono_query(ctx.raw_query, name).value_or("");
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
