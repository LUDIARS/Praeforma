// Domain: declared-frontend
// 既存のライブレビューの台帳・認可・結び付き判断を読み、表示項目だけ返す。
#include "pf/areas/a13_frontend/operations.hpp"

#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/live_review/text.hpp"
#include "pf/routes/revision_task_apply.hpp"
#include "pf/routes/revision_task_store.hpp"
#include "pf/routes/revision_tasks.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::frontend {
namespace {

Json moves(Call& call) {
	auto& db = call.db();
	const std::string project = call.text("project");
	const std::string id = call.text("id");
	// 既存 revision GET の順序と役割。別企画・削除済み企画を見せない。
	const std::string role = http::require_role(db, project, http::all_roles());
	routes::require_live_project(db, project);
	namespace rt = routes::revision_tasks;
	const auto task = rt::read_task(db, project, id);
	const auto payload = task ? rt::read_payload(db, project, id) : std::nullopt;
	if (!task || !payload) throw http::AppError::not_found("revision_task_not_found");
	const Json links = rt::describe_layout_links(db, project, *task, *payload);
	return live_review::revision_moves_view(*task, *payload, links, routes::can_apply_revision_layout(role));
}

}

std::vector<ScreenOperation> revision_operations() {
	return {
		{ .name = "revisions.moves", .level = Level::read, .about = "指摘のうち、部品を動かす物。動かす前と後、シーンに反映できるか",
			.input = { { "project", "text:40" }, { "id", "text:40" } },
			.output = { { "revision", "integer" }, { "canApply", "flag" }, { "items", Json::array({
				{ { "annotation", "text" }, { "shot", "text" }, { "label", "text" }, { "from", "text" }, { "to", "text" }, { "difference", "text" },
					{ "state", "=ready|applied|blocked" }, { "why", "text?" }, { "sceneRevision", "integer?" }, { "appliedAt", "iso?" } } }) } },
			.run = moves, .input_schema = {}, .output_schema = {} },
	};
}

}
