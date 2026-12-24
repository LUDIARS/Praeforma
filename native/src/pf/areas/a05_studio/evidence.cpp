// Domain: studio
#include "lapilli/json.hpp"
#include "pf/anatomia/client.hpp"
#include "pf/areas/a05_studio/graph.hpp"
#include "pf/areas/a05_studio/routes.hpp"
#include "pf/areas/a05_studio/sql.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/net/outbound.hpp"
#include "pf/routes/generation.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::studio {

using lapilli::Json;
using namespace pf::http;

namespace {

const std::vector<std::string>& review_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "reviewer" };
	return roles;
}

const zod::Schema& evidence_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "expectedProposalRevision", number()->int_()->positive() },
		{ "query", string()->trim()->min(1)->max(8000) },
	})->strict();
	return *schema;
}

portus::Reply record_evidence(const AppContext& app, portus::RequestContext& ctx) {
	const std::string pid = path_param(ctx, "pid"), scenario_id = path_param(ctx, "scenarioId"), proposal_id = path_param(ctx, "proposalId");
	std::string repo, proposal_name, query, scenario_revision;
	{
		auto lease = open_db(app);
		db::Connection& db = *lease;
		require_role(db, pid, review_roles());
		const auto scenario = select_one(db, db::ux_scenarios(), "(\"ux_scenarios\".\"id\" = ? AND \"ux_scenarios\".\"project_id\" = ?)", { scenario_id, pid });
		if (!scenario) throw AppError::not_found("ux_scenario_not_found");
		const Json body = routes::parse_body(ctx, evidence_schema(), "bad_body");
		const auto proposal = select_one(db, db::ux_boundary_proposals(),
			"(\"ux_boundary_proposals\".\"id\" = ? AND \"ux_boundary_proposals\".\"scenario_id\" = ?)", { proposal_id, scenario_id });
		if (!proposal) throw AppError::not_found("ux_boundary_proposal_not_found");
		if (lapilli::json::js_number_value(proposal->at("revision")) != lapilli::json::js_number_value(body.at("expectedProposalRevision")))
			throw AppError::conflict("ux_boundary_proposal_revision_conflict");
		const auto project = select_one(db, db::projects(), "\"projects\".\"id\" = ?", { pid });
		repo = project ? text_of(*project, "anatomiaRepo").value_or("") : "";
		if (repo.empty()) throw AppError::conflict("anatomia_repo_unset");
		proposal_name = proposal->at("name").get<std::string>();
		query = body.at("query").get<std::string>();
		scenario_revision = lapilli::json::stringify(scenario->at("revision"));
	}
	//Anatomia を待つ間は DB の接続を返しておく
	const Json graph = fetch_graph(repo, { "domain", proposal_name }, query);
	const Json organization = anatomia::domain_organization(repo);
	const Json payload{ { "graph", graph }, { "knowledgeHead", organization.at("knowledgeHead") }, { "sourceFreshness", "captured" } };

	auto lease = open_db(app);
	std::string returning;
	for (const auto& column : db::ux_evidence().columns) returning += (returning.empty() ? "\"" : ", \"") + column.name + "\"";
	//同じ出どころの根拠 (一意制約) は 409
	auto created = bound(*lease, "INSERT INTO \"ux_evidence\" (\"id\", \"scenario_id\", \"target_kind\", \"target_id\", \"kind\", \"source_project_key\", "
		"\"source_revision\", \"source_ref\", \"status\", \"scenario_revision\", \"payload\", \"recorded_by\") "
		"VALUES (?, ?, 'proposal', ?, 'anatomia', ?, ?, ?, ?, ?, ?, ?) ON CONFLICT DO NOTHING RETURNING " + returning,
		{ new_ulid(), scenario_id, proposal_id, repo, "graph-snapshot:sha256:" + routes::generation::digest(lapilli::json::stringify(graph)),
			"anatomia://" + repo + "/domain/" + net::encode_uri_component(proposal_name), graph.at("nodes").empty() ? "missing" : "candidate",
			scenario_revision, lapilli::json::stringify(payload), current_identity().user_id })
		.first([](const db::Row& row) { return db::read_row(row, db::ux_evidence()); });
	if (!created) throw AppError::conflict("ux_evidence_already_recorded");
	(*created)["isStale"] = false;
	return json_reply(Json{ { "evidence", std::move(*created) } }, 201);
}

}

portus::RouteDef evidence_route(const AppContext& app) {
	return portus::RouteDef("POST", "/api/projects/{pid}/ux-design/scenarios/{scenarioId}/proposals/{proposalId}/anatomia-evidence",
		[&app](portus::RequestContext& ctx) { return record_evidence(app, ctx); });
}

}
