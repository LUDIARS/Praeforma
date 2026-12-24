// Domain: scene-editing
#include "pf/routes/object_schemas.hpp"

#include "pf/routes/domain_schemas.hpp"

namespace pf::routes {

std::shared_ptr<zod::ObjectSchema> object_create_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "domain_id", string()->min(1) },
		{ "label", string()->min(1)->max(200) },
		{ "description", nullish(string()->trim()->max(4000)) },
		{ "placeholder_shape", optional(string()->max(40)) },
		{ "placeholder_color", optional(string()->regex(is_hex_color)) },
		{ "placeholder_image_asset_id", nullish(string()) },
		{ "parent_object_id", nullish(string()) },
	});
	return schema;
}

std::shared_ptr<zod::ObjectSchema> object_update_schema() {
	static const auto schema = object_create_schema()->partial();
	return schema;
}

std::shared_ptr<zod::ObjectSchema> object_attrs_bulk_schema() {
	using namespace zod;
	static const auto attr = object({
		{ "key", string()->min(1)->max(80) },
		{ "value", unknown() },
	});
	static const auto schema = object({ { "attrs", array(attr) } });
	return schema;
}

}
