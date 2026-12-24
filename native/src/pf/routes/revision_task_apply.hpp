// Domain: live-review
#pragma once
//ライブレビューの「シーンに反映」(PF-LR-6〜8、lib/revision-layout-apply.ts)。
//  C++ 版はシーンの書き込みも自分で行うので、タスクの行のロック・シーンの読み書き・layout_applied の記録を
//  1 つのトランザクションにできる (Node 版の 409 revision_layout_apply_unavailable は返さない)
#include <string>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"

namespace pf::routes::revision_tasks {

struct ApplyRequest {
	double expected_revision = 0;
	double expected_scene_revision = 0;
};

struct ApplyOutcome {
	lapilli::Json task;
	lapilli::Json document;
	std::string layout_id;
	std::string element_id;
	double scene_revision = 0;
};

//applyLayoutToScene: 404 revision_task_not_found / revision_annotation_not_found、400 revision_annotation_not_layout / invalid_scene、
//  409 revision_task_revision_conflict / scene_revision_conflict / revision_layout_*。断ったときはシーンもタスクも変えない
ApplyOutcome apply_layout_to_scene(db::Connection& db, const std::string& pid, const std::string& tid, const std::string& aid,
	const ApplyRequest& request, const std::string& actor);

//describeLayoutLinks: 配置の指摘ごとに、シーンの部品へ結び付くか (詳細の画面の「シーンに反映」のボタン)
lapilli::Json describe_layout_links(db::Connection& db, const std::string& pid, const lapilli::Json& task, const lapilli::Json& payload);

}
