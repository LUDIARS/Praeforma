// Domain: scene-editing
#include "pf/routes/layout_schemas.hpp"

namespace pf::routes {

namespace {

zod::SchemaPtr transform3() {
	static const auto schema = zod::array(zod::number(), std::nullopt, std::nullopt, 3);
	return schema;
}

zod::SchemaPtr position_schema() {
	static const auto schema = zod::union_({ transform3(), zod::array(zod::number(), std::nullopt, std::nullopt, 4) });
	return schema;
}

}

std::shared_ptr<zod::ObjectSchema> layout_create_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "name", string()->min(1)->max(200) },
		{ "description", nullish(string()->max(2000)) },
		{ "kind", optional(enum_({ "world-3d", "world-2d", "ui-2d" })) },
		{ "is_default", optional(boolean()) },
		{ "anatomia_scene_id", optional(string()->min(1)->max(200)) },
	});
	return schema;
}

std::shared_ptr<zod::ObjectSchema> layout_update_schema() {
	static const auto schema = layout_create_schema()->omit({ "anatomia_scene_id" })->partial();
	return schema;
}

std::shared_ptr<zod::ObjectSchema> layout_objects_bulk_schema() {
	using namespace zod;
	static const auto item = object({
		{ "id", optional(string()) },
		{ "object_id", string()->min(1) },
		{ "position", optional(position_schema()) },
		{ "rotation", optional(position_schema()) },
		{ "scale", optional(position_schema()) },
		{ "parent_layout_object_id", nullish(string()) },
		{ "lock_transform", optional(boolean()) },
		{ "ordinal", optional(number()->int_()->min(0)) },
	});
	static const auto schema = object({ { "items", array(item) } });
	return schema;
}

std::shared_ptr<zod::ObjectSchema> camera_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "name", string()->min(1)->max(80) },
		{ "kind", optional(enum_({ "perspective", "orthographic" })) },
		{ "position", optional(transform3()) },
		{ "target", optional(transform3()) },
		{ "up", optional(transform3()) },
		{ "fov", optional(number()->positive()) },
		{ "ortho_size", optional(number()->positive()) },
		{ "near", optional(number()->positive()) },
		{ "far", optional(number()->positive()) },
		{ "is_default", optional(boolean()) },
	});
	return schema;
}

std::shared_ptr<zod::ObjectSchema> camera_update_schema() {
	static const auto schema = camera_schema()->partial();
	return schema;
}

}
