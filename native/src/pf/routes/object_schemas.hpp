// Domain: scene-editing
#pragma once
//routes/objects.ts の zod スキーマ (定義の順も同じにする。出力のキー順と問題の順がこれで決まる)
#include "pf/zod/zod.hpp"

namespace pf::routes {

//createSchema
std::shared_ptr<zod::ObjectSchema> object_create_schema();
//updateSchema (createSchema.partial())
std::shared_ptr<zod::ObjectSchema> object_update_schema();
//attrsBulkSchema ({ attrs: [{ key, value: unknown }] })
std::shared_ptr<zod::ObjectSchema> object_attrs_bulk_schema();

}
