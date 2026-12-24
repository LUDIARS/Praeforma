// Domain: spec-authoring
#pragma once
//データ設計 (lib/data-design-input.ts の入力の形と shared/data-design-validation.ts の意味の決まり)
#include "lapilli/json.hpp"
#include "pf/zod/zod.hpp"

namespace pf::routes {

//dataDesignSchema
const zod::Schema& data_design_schema();
//saveDataDesignSchema ({ definition, expectedRevision })
const zod::Schema& save_data_design_schema();

//validateDataDesign: [{ severity, path, message }]。design は data_design_schema を通ったもの
lapilli::Json validate_data_design(const lapilli::Json& design);

}
