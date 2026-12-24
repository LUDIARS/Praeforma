// Domain: spec-authoring
#include "pf/routes/domain_schemas.hpp"

namespace pf::routes {

bool is_hex_color(const std::string& text) {
	if (text.size() != 7 || text[0] != '#') return false;
	for (std::size_t i = 1; i < 7; ++i) {
		const char c = text[i];
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
	}
	return true;
}

std::shared_ptr<zod::ObjectSchema> domain_create_schema() {
	using namespace zod;
	static const auto required_attr = object({
		{ "name", string()->min(1) },
		{ "type", enum_({ "string", "number", "boolean", "enum" }) },
		{ "default", optional(unknown()) },
		{ "enum", optional(array(string())) },
	});
	static const auto schema = object({
		{ "name", string()->min(1)->max(200) },
		{ "description", nullish(string()->max(2000)) },
		{ "color", optional(string()->regex(is_hex_color)) },
		{ "icon", nullish(string()->max(80)) },
		{ "parent_id", nullish(string()) },
		{ "max_count", nullish(number()->int_()->positive()) },
		{ "required_attrs", optional(array(required_attr)) },
		{ "anatomia_domain", nullish(string()->min(1)->max(120)) },
	});
	return schema;
}

std::shared_ptr<zod::ObjectSchema> domain_registration_schema() {
	using namespace zod;
	static const auto schema = domain_create_schema()->extend({
		{ "definition", optional(object({
			{ "kind", enum_({ "core", "business" }) },
			{ "value", string()->trim()->min(1)->max(4000) },
		})) },
	});
	return schema;
}

std::shared_ptr<zod::ObjectSchema> domain_update_schema() {
	static const auto schema = domain_create_schema()->partial();
	return schema;
}

}
