// Domain: screen-flow
//LLM トークエリアの会話 (feature/screen-flow.md §5)。会話は対象 1 つにつき 1 本で、最初の発話で作る
#include <algorithm>
#include <cstdio>

#include "pf/anatomia/client.hpp"
#include "pf/areas/a06_conversations/apply.hpp"
#include "pf/areas/a06_conversations/js_value.hpp"
#include "pf/areas/a06_conversations/prompt.hpp"
#include "pf/areas/a06_conversations/routes.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/events/management.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/middleware.hpp"
#include "pf/routes/export.hpp"
#include "pf/routes/generation.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::conversations {

namespace {

using db::Connection;
using http::AppContext;
using http::AppError;
using http::json_reply;
using http::path_param;
using lapilli::Json;
using HttpReply = portus::Reply;
using portus::RequestContext;

const std::vector<std::string> kEditRoles = { "owner", "planner" };
const std::vector<std::string> kTargetKinds = { "project", "domain", "layout", "object", "transition" };

const zod::Schema& start_schema() {
	using namespace zod;
	static const auto schema = object({ { "target_kind", enum_(kTargetKinds) }, { "target_id", string()->min(1) }, { "message", string()->min(1)->max(8000) } });
	return *schema;
}
const zod::Schema& message_schema() {
	using namespace zod;
	static const auto schema = object({ { "message", string()->min(1)->max(8000) } });
	return *schema;
}
const zod::Schema& apply_schema() {
	using namespace zod;
	static const auto schema = object({ { "indices", array(number()->int_()->min(0), 1, 50) } });
	return *schema;
}

std::optional<Json> select_one(Connection& db, const db::Table& table, const std::string& where, const std::vector<std::string>& values) {
	auto stmt = db.prepare(db::select_from(table) + " WHERE " + where + " LIMIT 1");
	int i = 1;
	for (const std::string& v : values) stmt.bind_text(i++, v);
	return stmt.first([&](const db::Row& row) { return db::read_row(row, table); });
}
Json select_messages(Connection& db, const std::string& conversation_id) {
	auto stmt = db.prepare(db::select_from(db::spec_messages()) + " WHERE \"conversation_id\" = ? ORDER BY \"created_at\" ASC");
	stmt.bind_all(conversation_id);
	Json rows = Json::array();
	stmt.for_each([&](const db::Row& row) { rows.push_back(db::read_row(row, db::spec_messages())); });
	return rows;
}
std::optional<Json> find_conversation(Connection& db, const std::string& pid, const std::string& kind, const std::string& id) {
	return select_one(db, db::spec_conversations(), "\"project_id\" = ? AND \"target_kind\" = ? AND \"target_id\" = ?", { pid, kind, id });
}
Json require_conversation(Connection& db, const std::string& pid, const std::string& cid) {
	auto conversation = select_one(db, db::spec_conversations(), "\"id\" = ? AND \"project_id\" = ?", { cid, pid });
	if (!conversation) throw AppError::not_found("conversation_not_found");
	return std::move(*conversation);
}

std::optional<std::string> optional_text(const Json& value) {
	return value.is_string() ? std::optional(value.get<std::string>()) : std::nullopt;
}

Target resolve_target(Connection& db, const std::string& pid, const std::string& kind, const std::string& id) {
	const auto require = [](std::optional<Json> row, const char* error) {
		if (!row) throw AppError::not_found(error);
		return std::move(*row);
	};
	const char* in_project = "\"id\" = ? AND \"project_id\" = ?";
	if (kind == "project") {
		const Json p = require(select_one(db, db::projects(), "\"id\" = ?", { pid }), "project_not_found");
		return { kind, pid, p.at("name").get<std::string>(), optional_text(p.at("description")) };
	}
	if (kind == "domain" || kind == "layout") {
		const bool domain = kind == "domain";
		const Json row = require(select_one(db, domain ? db::domains() : db::layouts(), in_project, { id, pid }), domain ? "domain_not_found" : "layout_not_found");
		return { kind, id, row.at("name").get<std::string>(), optional_text(row.at("description")) };
	}
	if (kind == "object") {
		//id は layout_objects.id (画面の上の配置)
		const Json placement = require(select_one(db, db::layout_objects(), "\"id\" = ?", { id }), "placement_not_found");
		const Json object = require(select_one(db, db::objects(), in_project, { placement.at("objectId").get<std::string>(), pid }), "object_not_found");
		return { kind, id, object.at("label").get<std::string>(), std::nullopt };
	}
	const Json t = require(select_one(db, db::transitions(), in_project, { id, pid }), "transition_not_found");
	const std::string condition = t.at("condition").get<std::string>();
	return { kind, id, optional_text(t.at("label")).value_or(t.at("trigger").get<std::string>() + (condition.empty() ? "" : " / " + condition)), std::nullopt };
}

//対象に効く Anatomia のドメイン名。画面・UI 要素・遷移は、所属する画面の主ドメインに従う
std::optional<std::string> target_anatomia_name(const Json& model, const Target& target) {
	const auto by_id = [](const Json& rows, const std::string& id) -> const Json* {
		for (const Json& row : rows)
			if (row.at("id") == id) return &row;
		return nullptr;
	};
	const Json& screens = model.at("screens");
	const Json* row = nullptr;
	if (target.kind == "domain") row = by_id(model.at("domains"), target.id);
	else if (target.kind == "layout") row = by_id(screens, target.id);
	else if (target.kind == "transition") {
		if (const Json* t = by_id(model.at("transitions"), target.id)) row = by_id(screens, t->at("fromLayoutId").get<std::string>());
	} else if (target.kind == "object") {
		for (const Json& s : screens) {
			for (const Json& w : s.at("widgets"))
				if (!row && w.at("placementId") == target.id) row = &s;
		}
	}
	return row ? optional_text(row->at("anatomiaDomain")) : std::nullopt;
}

//未設定・未連携・取得不能は状態だけ返す
void resolve_anatomia(PromptInput& input) {
	const auto url = anatomia::base_url();
	const auto repo = optional_text(input.model.at("anatomiaRepo"));
	input.status = AnatomiaStatus::unconfigured;
	if (!url || url->empty() || !repo || repo->empty()) return;
	const auto name = target_anatomia_name(input.model, input.target);
	input.status = AnatomiaStatus::unlinked;
	if (!name || name->empty()) return;
	try {
		for (auto& domain : anatomia::fetch_domains(*repo)) {
			if (domain.name != *name) continue;
			input.domain = std::move(domain);
			input.status = AnatomiaStatus::linked;
			return;
		}
	} catch (const std::exception& e) {
		//取得の失敗を「未設定」と偽らない (設定の事実として LLM に伝わってしまう)
		std::fprintf(stderr, "[anatomia] domain-view fetch failed (%s): %s\n", repo->c_str(), e.what());
		input.status = AnatomiaStatus::unavailable;
	}
}

void insert_message(Connection& db, const std::string& id, const std::string& conversation_id, const char* role, const std::string& content, const Json& proposals) {
	auto stmt = db.prepare("INSERT INTO \"spec_messages\" (\"id\", \"conversation_id\", \"role\", \"content\", \"proposals\") VALUES (?, ?, ?, ?, ?)");
	stmt.bind_all(id, conversation_id, role, content, lapilli::json::stringify(proposals));
	stmt.run();
}

//1 往復。戻り値は { userId, assistantId, content, proposals }。CLI を待つ間は DB の接続を持たない
Json run_turn(const http::LlmSlot& slot, const AppContext& app, const std::string& pid, const std::string& conversation_id, const Target& target, const std::string& message) {
	const std::string user_id = http::new_ulid();
	Json history;
	{
		auto lease = http::open_db(app);
		history = select_messages(*lease, conversation_id);
		insert_message(*lease, user_id, conversation_id, "user", message, Json::array());
	}
	Reply reply;
	const std::string assistant_id = http::new_ulid();
	try {
		const Json model = [&] {
			auto lease = http::open_db(app);
			return routes::load_export_model(*lease, pid);
		}();
		PromptInput input{ .model = model, .target = target, .domain = {}, .history = {}, .user_message = message };
		for (const Json& m : history) {
			const std::string role = m.at("role").get<std::string>();
			if (role == "user" || role == "assistant") input.history.push_back({ role == "user", m.at("content").get<std::string>() });
		}
		resolve_anatomia(input);
		reply = parse_reply(routes::generation::run(slot, routes::generation::Mode::plain, build_prompt(input), app));
		auto lease = http::open_db(app);
		insert_message(*lease, assistant_id, conversation_id, "assistant", reply.content, reply.proposals);
	} catch (const std::exception& failure) {
		//返答を得られなかった往復は残さない (次の指示が片側だけの会話になる)
		try {
			auto lease = http::open_db(app);
			auto stmt = lease->prepare("DELETE FROM \"spec_messages\" WHERE \"id\" = ?");
			stmt.bind_all(user_id);
			stmt.run();
		} catch (const std::exception&) {
		}
		//保存できない文字 (NUL など) は、要求ではなく返答の誤り
		if (const auto refused = http::database_refusal(failure); refused && refused->status() == 400)
			throw AppError("llm_bad_json", 502, Json{ { "reason", "unsupported_text" } });
		throw;
	}
	auto lease = http::open_db(app);
	auto touch = lease->prepare("UPDATE \"spec_conversations\" SET \"updated_at\" = ? WHERE \"id\" = ?");
	touch.bind_all(http::now_timestamp(), conversation_id);
	touch.run();
	return Json{ { "userId", user_id }, { "assistantId", assistant_id }, { "content", reply.content }, { "proposals", reply.proposals } };
}

HttpReply get_conversation(const AppContext& app, RequestContext& ctx) {
	auto lease = http::open_db(app);
	const std::string pid = path_param(ctx, "pid");
	http::require_role(*lease, pid, http::all_roles());
	const std::string kind = http::query_param(ctx, "target_kind"), id = http::query_param(ctx, "target_id");
	return json_reply(read_conversation(*lease, pid, kind, id));
}

//最初の発話: 会話を (無ければ) 作って 1 往復
HttpReply start_conversation(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid");
	Json data, conversation;
	Target target;
	std::optional<http::LlmSlot> slot;	//会話を作る前に取る
	{
		auto lease = http::open_db(app);
		http::require_role(*lease, pid, kEditRoles);
		data = routes::parse_body(ctx, start_schema(), "bad_body");
		target = resolve_target(*lease, pid, data.at("target_kind").get<std::string>(), data.at("target_id").get<std::string>());
		slot.emplace();
		auto existing = find_conversation(*lease, pid, target.kind, target.id);
		if (!existing) {
			const std::string cid = http::new_ulid();
			auto insert = lease->prepare("INSERT INTO \"spec_conversations\" (\"id\", \"project_id\", \"target_kind\", \"target_id\", \"title\", \"created_by\") VALUES (?, ?, ?, ?, ?, ?)");
			insert.bind_all(cid, pid, target.kind, target.id, target.name, http::current_identity().user_id);
			insert.run();
			existing = require_conversation(*lease, pid, cid);
			http::record_audit(*lease, { pid, "conversation.create", "conversation", cid, Json{ { "target", target.to_json() } } });
		}
		conversation = std::move(*existing);
	}
	const Json turn = run_turn(*slot, app, pid, conversation.at("id").get<std::string>(), target, data.at("message").get<std::string>());
	Json body = Json{ { "conversation", conversation } };
	for (auto it = turn.begin(); it != turn.end(); ++it) body[it.key()] = it.value();
	return json_reply(body, 201);
}

HttpReply post_message(const AppContext& app, RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid"), cid = path_param(ctx, "cid");
	Json data;
	Target target;
	{
		auto lease = http::open_db(app);
		http::require_role(*lease, pid, kEditRoles);
		data = routes::parse_body(ctx, message_schema(), "bad_body");
		const Json conversation = require_conversation(*lease, pid, cid);
		target = resolve_target(*lease, pid, conversation.at("targetKind").get<std::string>(), conversation.at("targetId").get<std::string>());
	}
	const http::LlmSlot slot;
	return json_reply(run_turn(slot, app, pid, cid, target, data.at("message").get<std::string>()), 201);
}

HttpReply apply_message(const AppContext& app, RequestContext& ctx) {
	auto lease = http::open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid"), cid = path_param(ctx, "cid"), mid = path_param(ctx, "mid");
	http::require_role(db, pid, kEditRoles);
	const Json data = routes::parse_body(ctx, apply_schema(), "bad_body");
	require_conversation(db, pid, cid);
	const auto message = select_one(db, db::spec_messages(), "\"id\" = ? AND \"conversation_id\" = ?", { mid, cid });
	if (!message) throw AppError::not_found("message_not_found");
	if (message->at("role") != "assistant") throw AppError::bad_request("not_assistant_message");
	//反映済みの提案は作り直さない (印は proposals[].applied)。印は最後にまとめて書くので、同じ要求の中の重なりは先に除く
	Json proposals = message->at("proposals");
	std::vector<double> requested, pending;
	Json skipped = Json::array();
	for (const Json& value : data.at("indices")) {
		const double index = lapilli::json::js_number_value(value);
		if (std::find(requested.begin(), requested.end(), index) != requested.end()) continue;
		requested.push_back(index);
		const Json* p = proposal_at(proposals, index);
		const Json* applied = p ? present(*p, "applied") : nullptr;
		if (applied && *applied == true) skipped.push_back(index);
		else pending.push_back(index);
	}
	const ApplyResult result = apply_proposals(db, pid, http::current_identity().user_id, proposals, pending);
	for (const Applied& change : result.applied) {
		if (change.kind != "spec") continue;
		events::publish_management_change({ .entity = "spec", .operation = "updated", .project_id = pid, .target_id = change.id,
			.change_id = "proposal:" + mid + ":" + lapilli::json::number_to_js_string(change.index), .origin = "ai" });
	}
	if (!result.applied.empty()) {
		for (const Applied& change : result.applied) proposals[static_cast<std::size_t>(change.index)]["applied"] = true;
		auto update = db.prepare("UPDATE \"spec_messages\" SET \"proposals\" = ?, \"applied\" = true WHERE \"id\" = ?");
		update.bind_all(lapilli::json::stringify(proposals), mid);
		update.run();
	}
	Json body = result.to_json();
	body["skipped"] = std::move(skipped);
	Json meta = Json{ { "message_id", mid } };
	for (auto it = body.begin(); it != body.end(); ++it) meta[it.key()] = it.value();
	http::record_audit(db, { pid, "conversation.apply", "conversation", cid, meta });
	return json_reply(body, result.failed ? 207 : 200);
}

}

Json read_conversation(Connection& db, const std::string& pid, const std::string& kind, const std::string& target_id) {
	if (!routes::has_role(kTargetKinds, kind) || target_id.empty()) throw AppError::bad_request("target_required");
	const auto conversation = find_conversation(db, pid, kind, target_id);
	if (!conversation) return Json{ { "conversation", nullptr }, { "messages", Json::array() } };
	return Json{ { "conversation", *conversation }, { "messages", select_messages(db, conversation->at("id").get<std::string>()) } };
}

std::vector<portus::RouteDef> conversation_routes(const AppContext& app) {
	const std::string base = "/api/projects/{pid}/conversations";
	std::vector<portus::RouteDef> r;
	r.emplace_back("GET", base, [&app](RequestContext& ctx) { return get_conversation(app, ctx); });
	r.emplace_back("POST", base, [&app](RequestContext& ctx) { return start_conversation(app, ctx); });
	r.emplace_back("POST", base + "/{cid}/messages", [&app](RequestContext& ctx) { return post_message(app, ctx); });
	r.emplace_back("POST", base + "/{cid}/messages/{mid}/apply", [&app](RequestContext& ctx) { return apply_message(app, ctx); });
	return r;
}

}
