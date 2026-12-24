// Domain: screen-flow
//担当06: 会話とドメイン候補 (server/src/routes/conversations.ts、domain-proposals.ts)
#include "pf/areas/a06_conversations/routes.hpp"
#include "pf/areas/areas.hpp"

namespace pf::areas {

namespace {

std::vector<portus::RouteDef> routes(const http::AppContext& app) {
	auto all = pf::conversations::conversation_routes(app);
	for (auto& route : pf::conversations::domain_proposal_routes(app)) all.push_back(std::move(route));
	return all;
}

}

Area conversations() { return { .name = "06-conversations", .routes = routes }; }

}
