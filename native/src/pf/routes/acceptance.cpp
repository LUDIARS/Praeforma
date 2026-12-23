#include "pf/routes/acceptance.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lapilli/text.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

//run を始め、結果を送れる役割
const std::vector<std::string>& run_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer", "programmer" };
	return roles;
}

const zod::Schema& start_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "layout_id", string()->min(1) },
		{ "platform", enum_({ "web", "unity", "webgl", "2d-web" }) },
		{ "trigger", optional(enum_({ "manual", "file-save", "cron", "ci" })) },
		{ "seed", nullish(string()) },
	});
	return *schema;
}

const zod::Schema& results_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "results", array(object({
			{ "acceptance_id", string()->min(1) },
			{ "status", enum_({ "pass", "fail", "skip", "error" }) },
			{ "observed", nullish(unknown()) },
			{ "error_message", nullish(string()) },
			{ "log_excerpt", nullish(string()->max(4096)) },
			{ "duration_ms", optional(number()->int_()->min(0)) },
		})) },
	});
	return *schema;
}

Json run_by_id(Connection& db, const std::string& rid) {
	auto stmt = db.prepare(db::select_from(db::acceptance_runs()) + " WHERE \"acceptance_runs\".\"id\" = ? LIMIT ?");
	stmt.bind_all(rid, 1);
	const auto row = stmt.first([](const db::Row& r) { return db::read_row(r, db::acceptance_runs()); });
	return row ? *row : Json();
}

Json results_of(Connection& db, const std::string& rid) {
	Json rows = Json::array();
	auto stmt = db.prepare(db::select_from(db::acceptance_results()) + " WHERE \"acceptance_results\".\"run_id\" = ?");
	stmt.bind_all(rid);
	stmt.for_each([&](const db::Row& r) { rows.push_back(db::read_row(r, db::acceptance_results())); });
	return rows;
}

//(r.x ?? null)
const Json* present(const Json& value, const char* key) {
	const Json* v = field(value, key);
	return v && !v->is_null() ? v : nullptr;
}

Reply list_runs(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, all_roles());
	const Page page = parse_pagination(ctx);
	const std::string status = hono_query(ctx.raw_query, "status").value_or("");
	const std::string layout = hono_query(ctx.raw_query, "layout").value_or("");
	std::string where = "\"acceptance_runs\".\"project_id\" = ?";
	if (!status.empty()) where += " AND \"acceptance_runs\".\"status\" = ?";
	if (!layout.empty()) where += " AND \"acceptance_runs\".\"layout_id\" = ?";
	auto stmt = db.prepare(db::select_from(db::acceptance_runs()) + " WHERE (" + where + ") ORDER BY \"acceptance_runs\".\"started_at\" desc LIMIT ? OFFSET ?");
	int index = 1;
	stmt.bind_text(index++, pid);
	if (!status.empty()) stmt.bind_text(index++, status);
	if (!layout.empty()) stmt.bind_text(index++, layout);
	bind_number(stmt, index++, page.limit);
	bind_number(stmt, index, page.offset);
	Json items = Json::array();
	stmt.for_each([&](const db::Row& r) { items.push_back(db::read_row(r, db::acceptance_runs())); });
	Json body = Json::object();
	body["items"] = std::move(items);
	body["limit"] = Json(page.limit);
	body["offset"] = Json(page.offset);
	return json_reply(body);
}

//run は project を問わず id だけで引く (Node 版と同じ)
Reply get_run(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	require_role(db, path_param(ctx, "pid"), all_roles());
	const std::string rid = path_param(ctx, "rid");
	Json run = run_by_id(db, rid);
	if (run.is_null()) throw AppError::not_found("not_found");
	Json body = Json::object();
	body["run"] = std::move(run);
	body["results"] = results_of(db, rid);
	return json_reply(body);
}

Reply start_run(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, run_roles());
	const Json input = parse_body(ctx, start_schema(), "bad_body");
	const std::string rid = new_ulid();
	const Json* trigger = field(input, "trigger");
	const Json* seed = present(input, "seed");
	auto insert = db.prepare("INSERT INTO \"acceptance_runs\" (\"id\", \"project_id\", \"layout_id\", \"platform\", \"trigger\", \"seed\", \"status\", \"triggered_by\") "
		"VALUES (?, ?, ?, ?, ?, ?, 'running', ?)");
	insert.bind_text(1, rid);
	insert.bind_text(2, pid);
	insert.bind_text(3, input.at("layout_id").get<std::string>());
	insert.bind_text(4, input.at("platform").get<std::string>());
	insert.bind_text(5, trigger ? trigger->get<std::string>() : "manual");
	if (seed) insert.bind_text(6, seed->get<std::string>());
	else insert.bind_null(6);
	insert.bind_text(7, current_identity().user_id);
	insert.run();
	record_audit(db, { pid, "acceptance.run_start", "acceptance_run", rid,
		Json{ { "platform", input.at("platform") }, { "layout_id", input.at("layout_id") } } });
	Json body = Json::object();
	body["run"] = run_by_id(db, rid);
	return json_reply(body, 201);
}

//結果の送信: (run, acceptance) ごとに消してから 1 文でまとめて入れる (トランザクションは無い。Node 版と同じ)
Reply post_results(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	require_role(db, path_param(ctx, "pid"), run_roles());
	const std::string rid = path_param(ctx, "rid");
	const Json input = parse_body(ctx, results_schema(), "bad_body");
	const Json& results = input.at("results");
	if (!results.empty()) {
		for (const Json& r : results) {
			auto del = db.prepare("DELETE FROM \"acceptance_results\" WHERE (\"acceptance_results\".\"run_id\" = ? AND \"acceptance_results\".\"acceptance_id\" = ?)");
			del.bind_all(rid, r.at("acceptance_id").get<std::string>());
			del.run();
		}
		std::string sql = "INSERT INTO \"acceptance_results\" (\"run_id\", \"acceptance_id\", \"status\", \"observed\", \"error_message\", \"log_excerpt\", \"duration_ms\") VALUES ";
		for (std::size_t i = 0; i < results.size(); ++i) sql += std::string(i ? ", " : "") + "(?, ?, ?, ?::jsonb, ?, ?, ?)";
		auto insert = db.prepare(sql);
		int index = 1;
		for (const Json& r : results) {
			insert.bind_text(index++, rid);
			insert.bind_text(index++, r.at("acceptance_id").get<std::string>());
			insert.bind_text(index++, r.at("status").get<std::string>());
			for (const char* key : { "observed", "error_message", "log_excerpt" }) {
				const Json* v = present(r, key);
				if (!v) insert.bind_null(index++);
				else if (std::string(key) == "observed") insert.bind_text(index++, lapilli::json::stringify(*v));
				else insert.bind_text(index++, v->get<std::string>());
			}
			const Json* duration = field(r, "duration_ms");
			bind_number(insert, index++, duration ? duration->get<double>() : 0);
		}
		insert.run();
	}
	Json body = Json::object();
	body["results"] = results_of(db, rid);
	return json_reply(body);
}

//--- lib/acceptance-summary.ts ---

Reply summary(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, all_roles());
	struct Run {
		std::string id, status, started_at;
		Json finished_at;
	};
	std::vector<Run> runs;
	//Node 版は 4 列だけ読む。行と並びは同じなので全列を読んで使う
	auto stmt = db.prepare(db::select_from(db::acceptance_runs()) +
		" WHERE \"acceptance_runs\".\"project_id\" = ? ORDER BY \"acceptance_runs\".\"started_at\" asc");
	stmt.bind_all(pid);
	stmt.for_each([&](const db::Row& r) {
		const Json row = db::read_row(r, db::acceptance_runs());
		runs.push_back({ row.at("id").get<std::string>(), row.at("status").get<std::string>(), row.at("startedAt").get<std::string>(), row.at("finishedAt") });
	});
	//pickLatestRun: started_at (ms。ISO の文字列の順と同じ) が新しいもの、同じなら id の大きいもの
	const Run* latest = nullptr;
	for (const Run& run : runs) {
		if (!latest || run.started_at > latest->started_at ||
			(run.started_at == latest->started_at && lapilli::text::js_compare(run.id, latest->id) > 0)) {
			latest = &run;
		}
	}
	Json by_status = Json::object();
	for (const Run& run : runs) by_status[run.status] = Json(by_status.value(run.status, 0.0) + 1);
	Json tally = Json::object();
	double passed = 0, failed = 0, blocked = 0, pending = 0, total = 0;
	if (latest) {
		auto res = db.prepare("SELECT \"status\" FROM \"acceptance_results\" WHERE \"acceptance_results\".\"run_id\" = ?");
		res.bind_all(latest->id);
		res.for_each([&](const db::Row& r) {
			const std::string status(r.text(0));
			++total;
			if (status == "pass") ++passed;
			else if (status == "fail") ++failed;
			else if (status == "error") ++blocked;
			else ++pending;
		});
	}
	tally["total"] = Json(total);
	tally["passed"] = Json(passed);
	tally["failed"] = Json(failed);
	tally["blocked"] = Json(blocked);
	tally["pending"] = Json(pending);
	//readSpecVersionHead: 版がまだ無ければ 0.0.0
	std::string version = "0.0.0";
	auto head = db.prepare("SELECT major::text, minor::text, patch::text FROM spec_version_heads WHERE project_id = ?");
	head.bind_all(pid);
	head.first([&](const db::Row& r) {
		version = std::string(r.text(0)) + "." + std::string(r.text(1)) + "." + std::string(r.text(2));
		return 0;
	});
	Json body = Json::object();
	body["projectId"] = pid;
	body["runs"] = Json{ { "total", Json(static_cast<double>(runs.size())) }, { "byStatus", std::move(by_status) } };
	if (latest) {
		Json run = Json::object();
		run["id"] = latest->id;
		run["status"] = latest->status;
		run["startedAt"] = latest->started_at;
		run["finishedAt"] = latest->finished_at;
		run["version"] = nullptr;
		body["latestRun"] = std::move(run);
	} else {
		body["latestRun"] = nullptr;
	}
	body["results"] = std::move(tally);
	body["specVersion"] = version;
	return json_reply(body);
}

}

std::vector<portus::RouteDef> acceptance_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string base = "/api/projects/{pid}/acceptance";
	r.emplace_back("GET", base + "/summary", [&app](RequestContext& ctx) { return summary(app, ctx); });
	r.emplace_back("GET", base + "/runs", [&app](RequestContext& ctx) { return list_runs(app, ctx); });
	r.emplace_back("GET", base + "/runs/{rid}", [&app](RequestContext& ctx) { return get_run(app, ctx); });
	r.emplace_back("POST", base + "/runs", [&app](RequestContext& ctx) { return start_run(app, ctx); });
	r.emplace_back("POST", base + "/runs/{rid}/results", [&app](RequestContext& ctx) { return post_results(app, ctx); });
	return r;
}

}
