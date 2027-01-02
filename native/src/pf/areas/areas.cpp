// Domain: native-server
#include "pf/areas/areas.hpp"

namespace pf::areas {

const std::vector<Area>& all() {
	static const std::vector<Area> areas = {
		auth_projects(), collab(), concept_sheets(), notion_sync(), studio(),
		conversations(), anatomia(), management(), references(), acceptance_events(), service_link(), declared_frontend(),
	};
	return areas;
}

}
