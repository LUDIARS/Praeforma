// Domain: screen-flow
#pragma once
#include <string>
#include <vector>
#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {
//loadExportModel (lib/export/load-model.ts)。無ければ 404 project_not_found。Cc への送出・会話の材料・ブランチの写しも使う
lapilli::Json load_export_model(db::Connection& db, const std::string& pid);
//buildSpecMarkdown (lib/export/spec-markdown.ts)
std::string export_spec_markdown(const lapilli::Json& model);
//buildFlowMermaid (lib/export/flow-mermaid.ts)
std::string export_flow_mermaid(const lapilli::Json& model, bool group = false, bool top_to_bottom = false);
std::vector<portus::RouteDef> export_routes(const http::AppContext& app);
}
