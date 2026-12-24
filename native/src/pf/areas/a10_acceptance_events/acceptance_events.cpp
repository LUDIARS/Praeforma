// Domain: acceptance-tracking
#include "pf/areas/a10_acceptance_events/acceptance_events.hpp"

#include <memory>
#include <optional>
#include <string>

#include "pf/areas/a10_acceptance_events/event_buffer.hpp"
#include "pf/json/v8_json_error.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::acceptance_events {

using lapilli::Json;
using pf::db::Connection;
using pf::routes::field;
using pf::routes::parse_body;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

const std::vector<std::string>& run_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer", "programmer" };
	return roles;
}

const zod::Schema& events_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "events", array(object({
			{ "name", string()->min(1)->max(120) },
			{ "ts", number()->int_()->positive() },
			{ "payload", optional(record(unknown())) },
		})) },
	});
	return *schema;
}

const zod::Schema& finish_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "status", enum_({ "passed", "failed", "error", "aborted" }) },
		{ "summary", optional(record(number())) },
	});
	return *schema;
}

void require_run(Connection& db, const std::string& pid, const std::string& rid) {
	if (!routes::in_project(db, "acceptance_runs", pid, rid)) throw AppError::not_found();
}

Reply post_events(const AppContext& app, EventBuffers& buffers, RequestContext& ctx) {
	auto lease = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*lease, pid, run_roles());
	const Json input = parse_body(ctx, events_schema(), "bad_body");
	require_run(*lease, pid, path_param(ctx, "rid"));
	std::vector<BufferedEvent> events;
	for (const Json& e : input.at("events")) events.push_back({ e.at("name").get<std::string>(), e.at("ts").get<double>() });
	Json body = Json::object();
	body["count"] = Json(static_cast<double>(events.size()));
	body["buffered"] = Json(static_cast<double>(buffers.append(path_param(ctx, "rid"), std::move(events))));
	return json_reply(body);
}

struct Evaluated {
	std::string acceptance_id;
	EvalResult result;
	bool skipped = false;	//error_message のキーごと無い
};

//応答の 1 件。error_message は対にならないサロゲートを \udXXX で書くので、Json を通さず文字列で組む
std::string to_json(const Evaluated& e) {
	const auto quoted = [](const std::string& s) { return lapilli::json::stringify(Json(s)); };
	std::string out = "{\"acceptance_id\":" + quoted(e.acceptance_id) + ",\"status\":" + quoted(e.result.status) + ",\"observed\":" +
		(e.result.observed ? lapilli::json::stringify(*e.result.observed) : "null");
	if (!e.skipped) out += ",\"error_message\":" + (e.result.error_message ? json::utf16_to_json(*e.result.error_message) : "null");
	return out + "}";
}

//評価して保存する。(run, acceptance) ごとに消してから 1 文でまとめて入れる (トランザクションは無い。Node 版と同じ)
Reply evaluate_events(const AppContext& app, const EventBuffers& buffers, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, run_roles());
	const std::string rid = path_param(ctx, "rid");
	require_run(db, pid, rid);
	Json items = Json::array();
	auto select = db.prepare(db::select_from(db::spec_acceptance()) + " WHERE (\"spec_acceptance\".\"level\" = ? AND \"spec_acceptance\".\"spec_id\" IN "
		"(SELECT \"id\" FROM \"specs\" WHERE (\"specs\".\"project_id\" = ? AND \"specs\".\"deleted_at\" IS NULL)))");
	select.bind_all("event", pid);
	select.for_each([&](const db::Row& r) { items.push_back(db::read_row(r, db::spec_acceptance())); });
	const std::vector<BufferedEvent> events = buffers.get(rid);
	std::vector<Evaluated> results;
	for (const Json& a : items) {
		const std::string id = a.at("id").get<std::string>();
		const Json& expression = a.at("expression");
		if (!a.at("enabled").get<bool>() || expression.is_null() || expression.get_ref<const std::string&>().empty()) {
			results.push_back({ id, { "skip", Json{ { "reason", "disabled_or_no_expression" } }, std::nullopt }, true });
			continue;
		}
		results.push_back({ id, eval_pattern(events, expression.get_ref<const std::string&>()) });
	}
	if (!results.empty()) {
		routes::in_transaction(db, [&] {
			routes::lock_row(db, "acceptance_runs", rid);
			for (const Evaluated& e : results) {
				auto del = db.prepare("DELETE FROM \"acceptance_results\" WHERE (\"acceptance_results\".\"run_id\" = ? AND \"acceptance_results\".\"acceptance_id\" = ?)");
				del.bind_all(rid, e.acceptance_id);
				del.run();
			}
			std::string sql = "INSERT INTO \"acceptance_results\" (\"run_id\", \"acceptance_id\", \"status\", \"observed\", \"error_message\", \"duration_ms\") VALUES ";
			for (std::size_t i = 0; i < results.size(); ++i) sql += i ? ", (?, ?, ?, ?::jsonb, ?, 0)" : "(?, ?, ?, ?::jsonb, ?, 0)";
			auto insert = db.prepare(sql);
			int index = 1;
			for (const Evaluated& e : results) {
				insert.bind_text(index++, rid);
				insert.bind_text(index++, e.acceptance_id);
				insert.bind_text(index++, e.result.status);
				if (e.result.observed) insert.bind_text(index++, lapilli::json::stringify(*e.result.observed));
				else insert.bind_null(index++);
				if (e.result.error_message) insert.bind_text(index++, json::utf16_to_utf8(*e.result.error_message));
				else insert.bind_null(index++);
			}
			insert.run();
		});
	}
	Reply reply = json_reply(Json::object());
	reply.body = "{\"evaluated\":" + std::to_string(results.size()) + ",\"results\":[";
	for (std::size_t i = 0; i < results.size(); ++i) reply.body += (i ? "," : "") + to_json(results[i]);
	reply.body += "]}";
	return reply;
}

Reply finish_run(const AppContext& app, EventBuffers& buffers, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string rid = path_param(ctx, "rid");
	require_role(db, pid, run_roles());
	const Json input = parse_body(ctx, finish_schema(), "bad_body");
	require_run(db, pid, rid);
	const Json* summary = field(input, "summary");
	auto update = db.prepare("UPDATE \"acceptance_runs\" SET \"finished_at\" = ?, \"status\" = ?, \"summary\" = ?::jsonb WHERE \"acceptance_runs\".\"id\" = ?");
	update.bind_all(now_timestamp(), input.at("status").get<std::string>(), summary ? lapilli::json::stringify(*summary) : std::string("{}"), rid);
	update.run();
	buffers.clear(rid);
	Json meta = Json::object();
	meta["status"] = input.at("status");
	if (summary) meta["summary"] = *summary;
	record_audit(db, { pid, "acceptance.run_finish", "acceptance_run", rid, meta });
	auto select = db.prepare(db::select_from(db::acceptance_runs()) + " WHERE \"acceptance_runs\".\"id\" = ? LIMIT ?");
	select.bind_all(rid, 1);
	auto run = select.first([](const db::Row& r) { return db::read_row(r, db::acceptance_runs()); });
	if (!run) throw AppError::not_found();
	Json body = Json::object();
	body["run"] = std::move(*run);
	return json_reply(body);
}

}

std::vector<portus::RouteDef> routes(const AppContext& app) {
	const auto buffers = std::make_shared<EventBuffers>();
	const std::string base = "/api/projects/{pid}/acceptance/runs/{rid}";
	std::vector<portus::RouteDef> r;
	r.emplace_back("POST", base + "/events", [&app, buffers](RequestContext& ctx) { return post_events(app, *buffers, ctx); });
	r.emplace_back("POST", base + "/evaluate-events", [&app, buffers](RequestContext& ctx) { return evaluate_events(app, *buffers, ctx); });
	r.emplace_back("POST", base + "/finish", [&app, buffers](RequestContext& ctx) { return finish_run(app, *buffers, ctx); });
	return r;
}

}
