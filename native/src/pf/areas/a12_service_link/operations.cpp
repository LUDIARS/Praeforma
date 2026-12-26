// Domain: service-link
#include "pf/areas/a12_service_link/operations.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <utility>

#include "lapilli/json.hpp"
#include "pf/auth/identity.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/middleware.hpp"
#include "pf/routes/design_core.hpp"
#include "pf/routes/fragment_core.hpp"
#include "pf/routes/read_core.hpp"
#include "pf/routes/revision_tasks.hpp"
#include "pf/routes/ux_design.hpp"
#include "portus/cbor.hpp"
#include "portus/util.hpp"

namespace pf::service_link {

using http::AppError;
using portus::Json;

namespace {

constexpr std::size_t kMaxText = 256;	//一つの値の bytes
constexpr double kMaxInteger = 9007199254740991.0;
//フレーム (1 MiB) に、応答の前に付く分を残す
constexpr std::size_t kMaxResult = std::size_t{ 1024 } * 1024 - 64;
//書いた後で応答を運べないと分かっては遅い。応答は書いた値を一段包んで返すので、本文も同じ形にして、応答より小さい上限で先に確かめる
constexpr portus::CborLimits kBodyLimits{ .max_bytes = std::size_t{ 256 } * 1024, .max_items = 60000 };

const Param project{ .name = "project", .http = "pid" };
const Param limit{ .name = "limit", .http = "limit", .kind = Param::Kind::integer };
const Param offset{ .name = "offset", .http = "offset", .kind = Param::Kind::integer };
const Param status{ .name = "status", .http = "status", .kind = Param::Kind::text };

constexpr Param in_body(std::string_view name) { return { .name = name, .http = name, .kind = Param::Kind::body }; }

//小数になり得る値を、必ず文字列にする (transport の CBOR は整数だけを運ぶ)。無いときと null はそのまま
void number_to_text(lapilli::Json& row, const char* list, const char* part, const char* field) {
	const auto items = row.find(list);
	if (items == row.end() || !items->is_array()) return;
	for (auto& item : *items) {
		if (!item.is_object() || !item.contains(part) || !item[part].is_object() || !item[part].contains(field)) continue;
		auto& value = item[part][field];
		if (value.is_number()) value = lapilli::json::stringify(value);
	}
}

void spec_numbers_to_text(lapilli::Json& row) {
	number_to_text(row, "measurements", "observed", "value");
	number_to_text(row, "contracts", "reward", "amount");
}

Refused refusal(const AppError& e) {
	switch (e.status()) {
	case 400:
	case 413: return { Code::invalid_argument, e.error() };
	case 403: return { Code::forbidden, e.error() };
	case 404: return { Code::not_found, e.error() };
	case 409: return { Code::conflict, e.error() };
	default: return { Code::unavailable, e.error() };
	}
}

}

Refused refused_by(const std::exception& e, std::string_view operation) {
	if (const auto* refused = dynamic_cast<const Refused*>(&e)) return *refused;
	if (const auto* error = dynamic_cast<const AppError*>(&e)) return refusal(*error);
	if (const auto error = http::database_refusal(e)) return refusal(*error);
	std::fprintf(stderr, "[service-link] %s failed: %s\n", std::string(operation).c_str(), e.what());
	return { Code::unavailable, "internal_error", true };
}

std::span<const ServiceOperation> service_operations() {
	static const std::vector<ServiceOperation> operations = {
		{ .number = 0x0601, .name = "project.list", .method = "GET", .path = "/api/projects",
			.params = { limit, offset, { .name = "q", .http = "q", .kind = Param::Kind::text }, { .name = "team", .http = "team", .kind = Param::Kind::text } } },
		{ .number = 0x0602, .name = "project.read", .method = "GET", .path = "/api/projects/{pid}", .params = { project } },
		{ .number = 0x0603, .name = "spec.list", .method = "GET", .path = "/api/projects/{pid}/specs", .params = { project, limit, offset, status }, .has_specs = true },
		{ .number = 0x0604, .name = "spec.read", .method = "GET", .path = "/api/projects/{pid}/specs/{sid}",
			.params = { project, { .name = "spec", .http = "sid" } }, .has_specs = true },
		{ .number = 0x0605, .name = "spec.fragment.list", .method = "GET", .path = "/api/projects/{pid}/spec-fragments",
			.params = { project, limit, offset, { .name = "disposition", .http = "disposition", .kind = Param::Kind::text } } },
		{ .number = 0x0606, .name = "ux.goal.read", .method = "GET", .path = "/api/projects/{pid}/ux-goal", .params = { project } },
		{ .number = 0x0607, .name = "revision.task.list", .method = "GET", .path = "/api/projects/{pid}/revision-tasks",
			.params = { project, limit, offset, status, { .name = "layout", .http = "layout_id", .kind = Param::Kind::text } } },
		//0x0608 は spec.structure.compose (chains.hpp)
		{ .number = 0x0609, .name = "spec.fragment.create", .method = "POST", .path = "/api/projects/{pid}/spec-fragments",
			.params = { project, in_body("content"), in_body("sourceEventId") } },
		{ .number = 0x060a, .name = "spec.proposal.decide", .method = "POST", .path = "/api/projects/{pid}/spec-versions/reconstructions/{rid}/decide",
			.params = { project, { .name = "proposal", .http = "rid" }, in_body("rejectedChanges") } },
		{ .number = 0x060b, .name = "revision.task.update", .method = "PATCH", .path = "/api/projects/{pid}/revision-tasks/{tid}",
			.params = { project, { .name = "task", .http = "tid" }, in_body("expectedRevision"), in_body("status"), in_body("assignee"), in_body("resolutionNote"),
				in_body("externalRef") } },
		{ .number = 0x060c, .name = "ux.evidence.create", .method = "POST", .path = "/api/projects/{pid}/ux-design/scenarios/{scenarioId}/evidence",
			.params = { project, { .name = "scenario", .http = "scenarioId" }, in_body("targetKind"), in_body("targetId"), in_body("kind"), in_body("sourceProjectKey"),
				in_body("sourceRevision"), in_body("sourceRef"), in_body("status"), in_body("expectedScenarioRevision"), in_body("expectedUseCaseRevision"),
				in_body("expectedCanvasRevision"), in_body("payload") } },
	};
	return operations;
}

void check_params(const ServiceOperation& operation, const Json& params) {
	for (const auto& [key, value] : params.members()) {
		const auto known = std::ranges::find(operation.params, std::string_view(key), &Param::name);
		if (known == operation.params.end()) throw Refused(Code::invalid_argument, "unknown field");
		if (known->kind == Param::Kind::body) continue;
		const std::string name(known->name);
		if (known->kind == Param::Kind::integer) {
			const double number = value.as_number(-1);
			if (!value.is_number() || std::trunc(number) != number || number < 0 || number > kMaxInteger) throw Refused(Code::invalid_argument, "invalid " + name);
		} else if (!value.is_string() || value.as_string().empty() || value.as_string().size() > kMaxText) {
			throw Refused(Code::invalid_argument, "invalid " + name);
		}
	}
	for (const Param& param : operation.params) {
		if (param.kind == Param::Kind::path && !params.find(param.name)) throw Refused(Code::invalid_argument, std::string(param.name) + " is required");
	}
}

Runner::Runner(const http::AppContext& app) {
	std::vector<portus::RouteDef> routes = routes::read_core_routes(app);
	for (auto more : { routes::design_core_routes(app), routes::fragment_core_routes(app), routes::revision_task_routes(app),
			 routes::ux_design_routes(app) }) {
		std::ranges::move(more, std::back_inserter(routes));
	}
	for (const ServiceOperation& operation : service_operations()) {
		const auto route = std::ranges::find_if(routes, [&](const portus::RouteDef& r) { return r.method == operation.method && r.path == operation.path; });
		if (route == routes.end()) throw std::logic_error("no route for " + std::string(operation.name));
		handlers_.push_back(route->handler);
	}
}

std::string Runner::run(const ServiceOperation& operation, const auth::Identity& caller, const Json& params) const {
	portus::RequestContext ctx;
	ctx.method = std::string(operation.method);
	ctx.path = std::string(operation.path);
	Json body = Json::object();
	for (const Param& param : operation.params) {
		const Json* value = params.find(param.name);
		if (!value) continue;
		if (param.kind == Param::Kind::body) {
			body.set(std::string(param.http), *value);
			continue;
		}
		const std::string text = value->is_string() ? value->as_string() : value->dump();
		if (param.kind == Param::Kind::path) {
			ctx.params.set(std::string(param.http), text);
		} else {
			ctx.raw_query += (ctx.raw_query.empty() ? "" : "&") + std::string(param.http) + "=" + portus::percent_encode_component(text);
		}
	}

	if (operation.writes()) {
		ctx.body = body.dump();
		if (!portus::cbor_encode(Json::object({ { "body", std::move(body) } }), kBodyLimits).bytes) throw Refused(Code::invalid_argument, "the request is too large");
	}

	const auto index = static_cast<std::size_t>(&operation - service_operations().data());
	const auth::IdentityScope scope(caller);
	std::optional<portus::Reply> reply;
	try {
		reply = handlers_.at(index)(ctx);
	} catch (const std::exception& e) {
		throw refused_by(e, operation.name);
	}

	auto result = lapilli::json::parse(reply->body);
	if (operation.has_specs) {
		if (const auto spec = result.find("spec"); spec != result.end()) spec_numbers_to_text(*spec);
		if (const auto items = result.find("items"); items != result.end()) std::ranges::for_each(*items, spec_numbers_to_text);
	}
	auto encoded = portus::cbor_encode(Json::parse(lapilli::json::stringify(result)), { .max_bytes = kMaxResult });
	if (encoded.bytes) return *std::move(encoded.bytes);
	switch (encoded.failure) {
	case portus::CborFailure::too_large:
	case portus::CborFailure::too_many_items: throw Refused(Code::result_too_large, "ask for fewer rows");
	default:
		std::fprintf(stderr, "[service-link] %s cannot be carried: %s\n", std::string(operation.name).c_str(), portus::to_string(encoded.failure));
		throw Refused(Code::unavailable, "the result cannot be carried");
	}
}

}
