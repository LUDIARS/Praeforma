// Domain: screen-flow
//担当07: Anatomia 突合・ドメイン定義の保存・Unity のシーン要件 (server/src/routes/anatomia.ts、domain-definitions.ts、unity-scene-specs.ts)
#include "pf/areas/a07_anatomia/routes.hpp"
#include "pf/areas/areas.hpp"

namespace pf::areas {

namespace {

std::vector<portus::RouteDef> routes(const http::AppContext& app) {
	std::vector<portus::RouteDef> out;
	for (const auto part : { a07::anatomia_routes, a07::domain_definition_save_routes, a07::unity_scene_spec_routes })
		for (auto& route : part(app)) out.push_back(std::move(route));
	return out;
}

}

Area anatomia() { return { .name = "07-anatomia", .routes = routes }; }

}
