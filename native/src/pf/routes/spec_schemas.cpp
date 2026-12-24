// Domain: spec-authoring
#include "pf/routes/spec_schemas.hpp"

#include <algorithm>

namespace pf::routes {

namespace {

using namespace zod;

constexpr double kSpecTermsMaxItems = 50;

std::shared_ptr<StringSchema> term_id() { return string()->trim()->min(1)->max(64); }
std::shared_ptr<StringSchema> text(double max) { return string()->trim()->max(max); }

//uniqueIds: 同じ id は 2 つ目以降に [index, 'id'] で custom の問題
void unique_ids(const Json& items, Context& ctx) {
	std::vector<std::string> seen;
	for (std::size_t i = 0; i < items.size(); ++i) {
		const Json& item = items[i];
		const auto it = item.find("id");
		if (it == item.end() || !it->is_string()) continue;
		const std::string id = it->get<std::string>();
		if (std::find(seen.begin(), seen.end(), id) != seen.end()) {
			ctx.push(Json(i));
			ctx.push(Json("id"));
			ctx.add("duplicate id \"" + id + "\"");
			ctx.pop();
			ctx.pop();
		}
		seen.push_back(id);
	}
}

SchemaPtr target_schema() {
	static const auto schema = object({
		{ "kind", enum_({ "object", "domain", "project", "layout", "transition" }) },
		{ "ref_id", string()->min(1) },
	});
	return schema;
}

SchemaPtr acceptance_item_schema() {
	static const auto schema = object({
		{ "id", optional(string()) },
		{ "ordinal", optional(number()->int_()->min(0)) },
		{ "text", string()->min(1)->max(2000) },
		{ "level", optional(enum_({ "manual", "assertion", "event" })) },
		{ "expression", nullish(string()) },
		{ "kind", optional(enum_({ "positive", "negative" })) },
		{ "enabled", optional(boolean()) },
	});
	return schema;
}

SchemaPtr priority() { return enum_({ "must", "should", "could", "wont" }); }
SchemaPtr category() { return enum_({ "behavior", "appearance", "data", "interaction" }); }
SchemaPtr status() { return enum_({ "draft", "review", "approved", "obsolete" }); }

}

SchemaPtr spec_measurements_schema() {
	static const auto observation = object({
		{ "value", number()->finite() },
		{ "unit", string()->trim()->min(1)->max(50) },
		{ "observedAt", nullable(string()->trim()->max(40)) },
		{ "ref", string()->trim()->min(1)->max(500) },
	})->strict();
	static const auto measurement = object({
		{ "id", term_id() },
		{ "subject", text(200) },
		{ "metric", string()->trim()->min(1)->max(200) },
		{ "unit", string()->trim()->min(1)->max(50) },
		{ "method", text(2000) },
		{ "period", text(200) },
		{ "target", text(2000) },
		{ "observed", nullable(observation) },
	})->strict();
	static const auto schema = super_refine(array(measurement, std::nullopt, kSpecTermsMaxItems), unique_ids);
	return schema;
}

SchemaPtr spec_contracts_schema() {
	static const auto reward = object({
		{ "content", text(500) },
		{ "amount", nullable(number()->finite()) },
		{ "unit", nullable(string()->trim()->max(50)) },
	})->strict();
	static const auto contract = object({
		{ "id", term_id() },
		{ "subject", text(200) },
		{ "condition", text(2000) },
		{ "judgement", text(2000) },
		{ "reward", reward },
		{ "grantTiming", text(500) },
		{ "exceptions", text(2000) },
	})->strict();
	static const auto schema = super_refine(array(contract, std::nullopt, kSpecTermsMaxItems), unique_ids);
	return schema;
}

std::shared_ptr<ObjectSchema> spec_create_schema() {
	static const auto schema = object({
		{ "code", string()->min(1)->max(100) },
		{ "title", string()->min(1)->max(200) },
		{ "description", nullish(string()->max(20000)) },
		{ "priority", optional(priority()) },
		{ "category", optional(category()) },
		{ "preconditions", optional(array(string())) },
		{ "postconditions", optional(array(string())) },
		{ "measurements", optional(spec_measurements_schema()) },
		{ "contracts", optional(spec_contracts_schema()) },
		{ "status", optional(status()) },
		{ "targets", optional(array(target_schema())) },
		{ "acceptance", optional(array(acceptance_item_schema())) },
	});
	return schema;
}

std::shared_ptr<ObjectSchema> spec_update_schema() {
	static const auto schema = object({
		{ "prev_version", number()->int_()->positive() },
		{ "title", optional(string()->min(1)->max(200)) },
		{ "description", nullish(string()->max(20000)) },
		{ "priority", optional(priority()) },
		{ "category", optional(category()) },
		{ "preconditions", optional(array(string())) },
		{ "postconditions", optional(array(string())) },
		{ "measurements", optional(spec_measurements_schema()) },
		{ "contracts", optional(spec_contracts_schema()) },
		{ "status", optional(status()) },
	});
	return schema;
}

std::shared_ptr<ObjectSchema> spec_targets_replace_schema() {
	static const auto schema = object({ { "targets", array(target_schema()) } });
	return schema;
}

std::shared_ptr<ObjectSchema> spec_acceptance_replace_schema() {
	static const auto schema = object({ { "items", array(acceptance_item_schema()) } });
	return schema;
}

}
