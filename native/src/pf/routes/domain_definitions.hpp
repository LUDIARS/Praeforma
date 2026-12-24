// Domain: spec-authoring
#pragma once
//段3: ドメインの価値定義と関連付け (routes/domain-definitions.ts) のうち、Anatomia を呼ばないもの
//  一覧、コアへのビジネスドメインの所属、要件との関連付け。定義の保存 (PUT /:did) は areas/a07_anatomia
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

std::vector<portus::RouteDef> domain_definition_routes(const http::AppContext& app);

}
