// Domain: spec-authoring
#pragma once
//段2: 中核の書き込み API (今は domains の POST / PATCH / DELETE)
#include <optional>
#include <string>
#include <vector>

#include "pf/db/pg.hpp"
#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> write_core_routes(const http::AppContext& app);

//会話の提案の適用 (areas/a06_conversations) も使う検査と既定ドメイン
//validateTransitionRefs: 両端の layout が project にあり、起点の配置 (空なら見ない) が from にあること。だめなら 400
void check_transition_refs(db::Connection& db, const std::string& pid, const std::string& from, const std::optional<std::string>& source,
	const std::string& to);
//ensureUiDomain: project の "UI" ドメインの id (無ければ作る)
std::string require_ui_domain(db::Connection& db, const std::string& pid);

}
