// Domain: scene-editing
#pragma once
//routes/layouts.ts の zod スキーマ (定義の順も同じにする。出力のキー順と問題の順がこれで決まる)
#include "pf/zod/zod.hpp"

namespace pf::routes {

//layoutCreateSchema
std::shared_ptr<zod::ObjectSchema> layout_create_schema();
//layoutUpdateSchema (omit anatomia_scene_id → partial)
std::shared_ptr<zod::ObjectSchema> layout_update_schema();
//layoutObjectsBulkSchema ({ items: [layoutObjectSchema] })
std::shared_ptr<zod::ObjectSchema> layout_objects_bulk_schema();
//cameraSchema
std::shared_ptr<zod::ObjectSchema> camera_schema();
//cameraSchema.partial()
std::shared_ptr<zod::ObjectSchema> camera_update_schema();

}
