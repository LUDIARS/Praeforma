// Domain: reference-materials
//担当09: 参照資料・フィードバック・アセット (server/src/routes/references.ts、reference-content.ts、feedback.ts、assets.ts)
#include "pf/areas/a09_references/routes.hpp"
#include "pf/areas/areas.hpp"

namespace pf::areas {

Area references() {
	return {
		.name = "09-references",
		.routes = [](const http::AppContext& app) {
			std::vector<portus::RouteDef> routes;
			pf::references::add_reference_routes(routes, app);
			pf::references::add_feedback_routes(routes, app);
			pf::references::add_asset_routes(routes, app);
			return routes;
		},
	};
}

}
