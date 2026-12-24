// Domain: spec-authoring
#pragma once
//routes/domains.ts の zod スキーマ (定義の順も同じにする。出力のキー順と問題の順がこれで決まる)
#include "pf/zod/zod.hpp"

namespace pf::routes {

//createSchema
std::shared_ptr<zod::ObjectSchema> domain_create_schema();
//registrationSchema (createSchema + definition)
std::shared_ptr<zod::ObjectSchema> domain_registration_schema();
//updateSchema (createSchema.partial())
std::shared_ptr<zod::ObjectSchema> domain_update_schema();

//JS の /^#[0-9a-fA-F]{6}$/
bool is_hex_color(const std::string& text);

}
