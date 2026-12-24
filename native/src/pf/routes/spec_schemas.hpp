// Domain: spec-authoring
#pragma once
//routes/specs.ts と shared/spec-terms.ts の zod スキーマ (定義の順も同じにする。出力のキー順と問題の順がこれで決まる)
#include "pf/zod/zod.hpp"

namespace pf::routes {

//shared/spec-terms.ts の measurementsSchema / contractsSchema
zod::SchemaPtr spec_measurements_schema();
zod::SchemaPtr spec_contracts_schema();

//routes/specs.ts の createSchema / updateSchema / targetsReplaceSchema / acceptanceReplaceSchema
std::shared_ptr<zod::ObjectSchema> spec_create_schema();
std::shared_ptr<zod::ObjectSchema> spec_update_schema();
std::shared_ptr<zod::ObjectSchema> spec_targets_replace_schema();
std::shared_ptr<zod::ObjectSchema> spec_acceptance_replace_schema();

}
