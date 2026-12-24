// Domain: screen-flow
#pragma once
//routes/transitions.ts の zod スキーマ (定義の順も同じにする。出力のキー順と問題の順がこれで決まる)
#include <string>

#include "pf/zod/zod.hpp"

namespace pf::routes {

//createSchema (trigger・condition・ordinal は既定値つき)
std::shared_ptr<zod::ObjectSchema> transition_create_schema();
//updateSchema (createSchema.partial().extend({ version }))。partial なので既定値は入らない
std::shared_ptr<zod::ObjectSchema> transition_update_schema();

//TRIGGER_PATTERN: /^(tap|submit|timeout|event:[A-Za-z0-9_.-]{1,80})$/ (JS の $ は末尾だけ)
bool is_transition_trigger(const std::string& text);

}
