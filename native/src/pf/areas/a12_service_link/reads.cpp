// Domain: service-link
#include "pf/areas/a12_service_link/reads.hpp"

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

const Param project{ .name = "project", .http = "pid", .in_path = true };
const Param limit{ .name = "limit", .http = "limit", .kind = Param::Kind::integer };
const Param offset{ .name = "offset", .http = "offset", .kind = Param::Kind::integer };
const Param status{ .name = "status", .http = "status" };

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
	case 400: return { Code::invalid_argument, e.error() };
	case 403: return { Code::forbidden, e.error() };
	case 404: return { Code::not_found, e.error() };
	case 409: return { Code::conflict, e.error() };
	default: return { Code::unavailable, e.error() };
	}
}

}

std::span<const ReadOperation> read_operations() {
	static const std::vector<ReadOperation> operations = {
		{ .number = 0x0601, .name = "project.list", .path = "/api/projects",
			.params = { limit, offset, { .name = "q", .http = "q" }, { .name = "team", .http = "team" } } },
		{ .number = 0x0602, .name = "project.read", .path = "/api/projects/{pid}", .params = { project } },
		{ .number = 0x0603, .name = "spec.list", .path = "/api/projects/{pid}/specs", .params = { project, limit, offset, status }, .has_specs = true },
		{ .number = 0x0604, .name = "spec.read", .path = "/api/projects/{pid}/specs/{sid}",
			.params = { project, { .name = "spec", .http = "sid", .in_path = true } }, .has_specs = true },
		{ .number = 0x0605, .name = "spec.fragment.list", .path = "/api/projects/{pid}/spec-fragments",
			.params = { project, limit, offset, { .name = "disposition", .http = "disposition" } } },
		{ .number = 0x0606, .name = "ux.goal.read", .path = "/api/projects/{pid}/ux-goal", .params = { project } },
		{ .number = 0x0607, .name = "revision.task.list", .path = "/api/projects/{pid}/revision-tasks",
			.params = { project, limit, offset, status, { .name = "layout", .http = "layout_id" } } },
	};
	return operations;
}

void check_params(const ReadOperation& operation, const Json& params) {
	for (const auto& [key, value] : params.members()) {
		const auto known = std::ranges::find(operation.params, std::string_view(key), &Param::name);
		if (known == operation.params.end()) throw Refused(Code::invalid_argument, "unknown field");
		const std::string name(known->name);
		if (known->kind == Param::Kind::integer) {
			const double number = value.as_number(-1);
			if (!value.is_number() || std::trunc(number) != number || number < 0 || number > kMaxInteger) throw Refused(Code::invalid_argument, "invalid " + name);
		} else if (!value.is_string() || value.as_string().empty() || value.as_string().size() > kMaxText) {
			throw Refused(Code::invalid_argument, "invalid " + name);
		}
	}
	for (const Param& param : operation.params) {
		if (param.in_path && !params.find(param.name)) throw Refused(Code::invalid_argument, std::string(param.name) + " is required");
	}
}

Reader::Reader(const http::AppContext& app) {
	std::vector<portus::RouteDef> routes = routes::read_core_routes(app);
	for (auto more : { routes::design_core_routes(app), routes::fragment_core_routes(app), routes::revision_task_routes(app) }) {
		std::ranges::move(more, std::back_inserter(routes));
	}
	for (const ReadOperation& operation : read_operations()) {
		const auto route = std::ranges::find_if(routes, [&](const portus::RouteDef& r) { return r.method == "GET" && r.path == operation.path; });
		if (route == routes.end()) throw std::logic_error("no route for " + std::string(operation.name));
		handlers_.push_back(route->handler);
	}
}

std::string Reader::read(const ReadOperation& operation, const std::string& caller, const Json& params) const {
	portus::RequestContext ctx;
	ctx.method = "GET";
	ctx.path = std::string(operation.path);
	for (const Param& param : operation.params) {
		const Json* value = params.find(param.name);
		if (!value) continue;
		const std::string text = value->is_string() ? value->as_string() : value->dump();
		if (param.in_path) {
			ctx.params.set(std::string(param.http), text);
		} else {
			ctx.raw_query += (ctx.raw_query.empty() ? "" : "&") + std::string(param.http) + "=" + portus::percent_encode_component(text);
		}
	}

	const auto index = static_cast<std::size_t>(&operation - read_operations().data());
	const auth::IdentityScope scope({ .user_id = "service:" + caller, .role = "viewer", .display_name = {}, .project_key = {}, .service = true });
	std::optional<portus::Reply> reply;
	try {
		reply = handlers_.at(index)(ctx);
	} catch (const AppError& e) {
		throw refusal(e);
	} catch (const std::exception& e) {
		if (const auto refused = http::database_refusal(e)) throw refusal(*refused);
		std::fprintf(stderr, "[service-link] %s failed: %s\n", std::string(operation.name).c_str(), e.what());
		throw Refused(Code::unavailable, "internal_error", true);
	}

	auto body = lapilli::json::parse(reply->body);
	if (operation.has_specs) {
		if (const auto spec = body.find("spec"); spec != body.end()) spec_numbers_to_text(*spec);
		if (const auto items = body.find("items"); items != body.end()) std::ranges::for_each(*items, spec_numbers_to_text);
	}
	auto encoded = portus::cbor_encode(Json::parse(lapilli::json::stringify(body)), { .max_bytes = kMaxResult });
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
