// Domain: spec-authoring
#pragma once
//shared/spec-terms.ts の parseSpecTerms + specTermIssues。
//保存値を zod と同じ規則で検査し (違反は例外)、未定義の箇所と食い違いを未解決事項として返す
#include "lapilli/json.hpp"

namespace pf::text {

//measurements / contracts は specs 行の値 (JSON 文字列・配列・null)。壊れていれば std::runtime_error
lapilli::Json spec_term_issues(const lapilli::Json& measurements, const lapilli::Json& contracts);

}
