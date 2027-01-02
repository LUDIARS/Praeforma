// Domain: live-review
#include "pf/routes/revision_tasks.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>

#include "lapilli/js_math.hpp"
#include "lapilli/text.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/live_review/schema.hpp"
#include "pf/live_review/status.hpp"
#include "pf/routes/revision_task_apply.hpp"
#include "pf/routes/revision_task_store.hpp"
#include "pf/routes/revision_task_submit.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::routes {

using lapilli::Json;
using http::AppError;
using portus::Reply;
using portus::RequestContext;

namespace {

namespace rt = revision_tasks;

//編集 (owner / planner / designer / programmer / reviewer)。閲覧は全役割
const std::vector<std::string> kEditRoles{ "owner", "planner", "designer", "programmer", "reviewer" };
//「シーンに反映」はシーンを書くので、シーンの保存と同じ役割 (routes/scene-editor.ts)
const std::vector<std::string> kSceneEditRoles{ "owner", "planner" };
constexpr std::size_t kPatchBodyBytes = 32768;
constexpr std::size_t kApplyBodyBytes = 4096;

struct Request {
	db::Connection& db;
	const std::string& pid;
	const std::string& role;
	RequestContext& ctx;
};
using Handler = std::function<Reply(Request&)>;

//parseStatus: 空は絞らない、知らない状態は 400 invalid_status
std::optional<std::string> parse_status(const std::string& value) {
	if (value.empty()) return std::nullopt;
	const auto& names = live_review::status_names();
	if (std::find(names.begin(), names.end(), value) == names.end()) throw AppError::bad_request("invalid_status");
	return value;
}

//blankToNull: 送られなければ今の値、null・空白だけなら null、それ以外は trim した値
std::optional<std::string> blank_to_null(const Json& patch, const char* key, const Json& current) {
	const auto it = patch.find(key);
	if (it == patch.end()) return current.is_null() ? std::nullopt : std::optional<std::string>(current.get<std::string>());
	if (it->is_null()) return std::nullopt;
	const std::string trimmed = lapilli::text::js_trim(it->get<std::string>());
	return trimmed.empty() ? std::nullopt : std::optional<std::string>(trimmed);
}

Reply submit(Request& r) {
	require_edit(r.role, kEditRoles);
	enforce_body_limit(r.ctx, live_review::limits::body_bytes);
	auto result = rt::submit(r.db, r.pid, r.ctx.body, http::current_identity().user_id, live_review::limits::project_image_bytes);
	return http::json_reply(result.body, result.status);
}

Reply list(Request& r) {
	const http::Page page = http::parse_pagination(r.ctx);
	if (!lapilli::js_math::js_is_integer(page.limit) || !lapilli::js_math::js_is_integer(page.offset)) throw AppError::bad_request("invalid_page");
	rt::ListQuery query;
	query.status = parse_status(http::query_param(r.ctx, "status"));
	const std::string layout_id = http::query_param(r.ctx, "layout_id");
	if (!layout_id.empty()) query.layout_id = layout_id;
	query.limit = page.limit;
	query.offset = page.offset;
	auto listed = rt::list_tasks(r.db, r.pid, query);
	Json body = Json::object();
	body["items"] = std::move(listed.items);
	body["hasMore"] = listed.has_more;
	body["counts"] = rt::count_tasks(r.db, r.pid);
	body["canEdit"] = has_role(kEditRoles, r.role);
	body["limit"] = page.limit;
	body["offset"] = page.offset;
	return http::json_reply(body);
}

Reply detail(Request& r) {
	const std::string tid = http::path_param(r.ctx, "tid");
	auto task = rt::read_task(r.db, r.pid, tid);
	auto payload = task ? rt::read_payload(r.db, r.pid, tid) : std::nullopt;
	if (!task || !payload) throw AppError::not_found("revision_task_not_found");
	Json body = Json::object();
	body["task"] = *task;
	body["payload"] = *payload;
	body["images"] = rt::list_images(r.db, r.pid, tid);
	body["canEdit"] = has_role(kEditRoles, r.role);
	body["canApplyLayout"] = can_apply_revision_layout(r.role);
	body["layoutLinks"] = rt::describe_layout_links(r.db, r.pid, *task, *payload);
	return http::json_reply(body);
}

Reply image(Request& r) {
	auto stored = rt::read_image(r.db, r.pid, http::path_param(r.ctx, "tid"), http::path_param(r.ctx, "shotId"));
	if (!stored) throw AppError::not_found("revision_task_image_not_found");
	//画像はアプリの画面がそのまま写る。種類を推測させず、文書として動かさない
	return Reply(200, std::move(stored->bytes), {
		{ "content-type", stored->content_type },
		{ "x-content-type-options", "nosniff" },
		{ "content-security-policy", "default-src 'none'; sandbox" },
	});
}

Reply patch(Request& r) {
	require_edit(r.role, kEditRoles);
	enforce_body_limit(r.ctx, kPatchBodyBytes);
	const Json data = parse_body(r.ctx, live_review::patch_schema(), "invalid_revision_task_patch");
	const std::string tid = http::path_param(r.ctx, "tid");
	const auto current = rt::read_task(r.db, r.pid, tid);
	if (!current) throw AppError::not_found("revision_task_not_found");
	const double expected = data.at("expectedRevision").get<double>();
	if (current->at("revision").get<double>() != expected) throw AppError::conflict("revision_task_revision_conflict");
	const std::string now = http::now_timestamp();
	const auto status = data.find("status");
	const std::optional<std::string> requested = status == data.end() ? std::nullopt : std::optional<std::string>(status->get<std::string>());
	const Json& resolved_at = current->at("resolvedAt");
	const live_review::StatusState state{ current->at("status").get<std::string>(),
		resolved_at.is_null() ? std::nullopt : std::optional<std::string>(resolved_at.get<std::string>()) };
	const auto plan = live_review::plan_status(state, requested, now);
	if (!plan) {
		//{ from, to: patch.status } (送られなければ to は書かれない)
		Json detail{ { "from", state.status } };
		if (requested) detail["to"] = *requested;
		throw AppError::conflict("revision_task_invalid_transition", detail);
	}
	rt::TaskUpdate fields;
	fields.status = plan->status;
	fields.resolved_at = plan->resolved_at;
	fields.assignee = blank_to_null(data, "assignee", current->at("assignee"));
	const auto note = data.find("resolutionNote");
	fields.resolution_note = note == data.end() ? current->at("resolutionNote").get<std::string>() : note->get<std::string>();
	fields.external_ref = blank_to_null(data, "externalRef", current->at("externalRef"));
	//読んでから書くまでのあいだに別の要求が動かした
	if (!rt::update_task(r.db, r.pid, tid, expected, fields, http::current_identity().user_id, now)) throw AppError::conflict("revision_task_revision_conflict");
	auto task = rt::read_task(r.db, r.pid, tid);
	if (!task) throw AppError::not_found("revision_task_not_found");
	return http::json_reply(Json{ { "task", std::move(*task) } });
}

//PF-LR-6〜8: 人が押したときだけ、シーンの部品を動かす。シーンとタスクは一緒に変わる
Reply apply(Request& r) {
	require_edit(r.role, kSceneEditRoles);
	enforce_body_limit(r.ctx, kApplyBodyBytes);
	const Json data = parse_body(r.ctx, live_review::apply_request_schema(), "invalid_layout_apply");
	const std::string tid = http::path_param(r.ctx, "tid");
	const std::string aid = http::path_param(r.ctx, "aid");
	const rt::ApplyRequest request{ data.at("expectedRevision").get<double>(), data.at("expectedSceneRevision").get<double>() };
	auto outcome = rt::apply_layout_to_scene(r.db, r.pid, tid, aid, request, http::current_identity().user_id);
	http::record_audit(r.db, { r.pid, "scene.save", "layout", outcome.layout_id,
		Json{ { "revision", outcome.scene_revision }, { "source", "revision-task" }, { "taskId", tid }, { "annotationId", aid }, { "elementId", outcome.element_id } } });
	Json body = Json::object();
	body["task"] = std::move(outcome.task);
	body["document"] = std::move(outcome.document);
	body["layoutId"] = outcome.layout_id;
	body["elementId"] = outcome.element_id;
	return http::json_reply(body);
}

Reply delete_image(Request& r) {
	require_edit(r.role, kEditRoles);
	const auto outcome = rt::delete_image(r.db, r.pid, http::path_param(r.ctx, "tid"), http::path_param(r.ctx, "shotId"), http::now_timestamp());
	if (outcome == rt::ImageDelete::missing) throw AppError::not_found("revision_task_image_not_found");
	return http::json_reply(Json{ { "deleted", true }, { "alreadyDeleted", outcome == rt::ImageDelete::already } });
}

}

bool can_apply_revision_layout(const std::string& role) { return has_role(kSceneEditRoles, role); }

std::vector<portus::RouteDef> revision_task_routes(const http::AppContext& app) {
	const std::string base = "/api/projects/{pid}/revision-tasks";
	std::vector<portus::RouteDef> routes;
	//requireAuth → requireRole(閲覧) → 削除されていない project か、の順はどのルートも同じ
	const auto add = [&](const char* method, const std::string& path, Handler handler) {
		routes.emplace_back(method, base + path, [&app, handler = std::move(handler)](RequestContext& ctx) -> Reply {
			auto lease = http::open_db(app);
			auto& db = *lease;
			const std::string pid = http::path_param(ctx, "pid");
			const std::string role = http::require_role(db, pid, http::all_roles());
			require_live_project(db, pid);
			Request request{ db, pid, role, ctx };
			return handler(request);
		});
	};
	add("POST", "", submit);
	add("GET", "", list);
	add("GET", "/{tid}", detail);
	add("GET", "/{tid}/images/{shotId}", image);
	add("PATCH", "/{tid}", patch);
	add("POST", "/{tid}/annotations/{aid}/apply-to-scene", apply);
	add("DELETE", "/{tid}/images/{shotId}", delete_image);
	return routes;
}

}
