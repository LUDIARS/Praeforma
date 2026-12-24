// Domain: notion-sync
//担当04: Notion 同期 (server/src/routes/notion-sync.ts、lib/notion-*.ts)
#include <algorithm>
#include <cmath>

#include "pf/areas/a04_notion_sync/js_value.hpp"
#include "pf/areas/a04_notion_sync/notion_sync.hpp"
#include "pf/areas/areas.hpp"
#include "pf/config.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::areas {

namespace {

using namespace pf::http;
using lapilli::Json;
using portus::Reply;
using portus::RequestContext;

//手動と定期の同期が、429 の待ち時間を共有する 1 つの実体 (index.ts の notionSync)。設定が壊れていれば例外
notion::Sync& sync() {
	static notion::Sync instance(process_env("PRAEFORMA_NOTION_TOKEN"), notion::interval_from(process_env("PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS")));
	return instance;
}

//router.use('*', requireAuth, requireRole(['owner', 'planner']), bodyLimit(4096)) と project の存在確認。project id を返す
std::string enter(const AppContext& app, const RequestContext& ctx) {
	auto db = open_db(app);
	const std::string pid = path_param(ctx, "pid");
	require_role(*db, pid, { "owner", "planner" });
	routes::enforce_body_limit(ctx, 4096);
	routes::require_live_project(*db, pid);
	return pid;
}

const zod::Schema& release_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "kind", enum_({ "spec", "sprint", "disposition" }) },
		{ "entityId", string()->min(1)->max(200) },
		{ "confirmedAbsent", literal(true) },
	})->strict();
	return *schema;
}

Reply get_status(const AppContext& app, RequestContext& ctx) { return json_reply(sync().status(app, enter(app, ctx))); }

Reply put_settings(const AppContext& app, RequestContext& ctx) {
	const std::string pid = enter(app, ctx);
	const auto body = request_json(ctx);
	const auto input = notion::parse_settings(body ? &*body : nullptr);
	if (!input) throw AppError::bad_request("invalid_notion_settings");
	return json_reply(sync().configure(app, pid, current_identity().user_id, *input));
}

Reply post_run(const AppContext& app, RequestContext& ctx) {
	const std::string pid = enter(app, ctx);
	try {
		//サーバが止まるとき、接続が閉じた印で Notion の応答待ちを打ち切る
		const auto result = sync().run(app, pid, current_identity().user_id, ctx.disconnected);
		return json_reply(result ? result->to_json() : Json(nullptr));
	} catch (const AppError& e) {
		if (e.error() != "notion_rate_limited") throw;
		Reply reply = json_reply(e.to_json(), e.status());
		const double retry_at = notion::js::date_parse(&e.to_json().at("detail").at("retryAt")).value_or(0);
		const double seconds = std::max(1.0, std::ceil((retry_at - sync().now()) / 1000));
		reply.headers.emplace_back("retry-after", lapilli::json::number_to_js_string(seconds));
		return reply;
	}
}

Reply post_retry(const AppContext& app, RequestContext& ctx) {
	const std::string pid = enter(app, ctx);
	const auto body = request_json(ctx);
	const auto input = zod::safe_parse(release_schema(), body ? &*body : nullptr);
	if (!input.success()) throw AppError::bad_request("notion_absence_confirmation_required");
	sync().allow_retry(app, pid, current_identity().user_id, input.data->at("kind").get<std::string>(), input.data->at("entityId").get<std::string>());
	return json_reply(Json{ { "ok", true } });
}

std::vector<portus::RouteDef> routes(const AppContext& app) {
	const std::string base = "/api/projects/{pid}/notion-sync";
	std::vector<portus::RouteDef> r;
	r.emplace_back("GET", base, [&app](RequestContext& ctx) { return get_status(app, ctx); });
	r.emplace_back("PUT", base, [&app](RequestContext& ctx) { return put_settings(app, ctx); });
	r.emplace_back("POST", base + "/run", [&app](RequestContext& ctx) { return post_run(app, ctx); });
	r.emplace_back("POST", base + "/retry-confirmed-absent", [&app](RequestContext& ctx) { return post_retry(app, ctx); });
	return r;
}

//間隔の設定が壊れていれば、Node 版と同じく起動しない
void prepare(AppContext&, Runtime&) { sync(); }

void start(Runtime& runtime, const AppContext& app) {
	if (app.db.ok) sync().start(runtime, app);
}

}

Area notion_sync() { return { .name = "04-notion-sync", .prepare = prepare, .routes = routes, .start = start }; }

}
