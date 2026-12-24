// Domain: management-events
#include "pf/areas/a08_management/audit_actions.hpp"

#include <array>
#include <utility>

namespace pf::management {

namespace {
constexpr EventType kSpecUpdated{ "spec", "updated" };
constexpr EventType kSceneUpdated{ "scene", "updated" };
constexpr EventType kDomainUpdated{ "domain", "updated" };

constexpr std::array<std::pair<std::string_view, EventType>, 16> kPublished{ {
	{ "spec.create", { "spec", "created" } },
	{ "spec.update", kSpecUpdated },
	{ "spec.delete", { "spec", "deleted" } },
	{ "spec.targets_replace", kSpecUpdated },
	{ "spec.acceptance_replace", kSpecUpdated },
	{ "layout.create", { "scene", "created" } },
	{ "layout.update", kSceneUpdated },
	{ "layout.delete", { "scene", "deleted" } },
	{ "layout.placements_replace", kSceneUpdated },
	{ "scene.save", kSceneUpdated },
	{ "domain.create", { "domain", "created" } },
	{ "domain.update", kDomainUpdated },
	{ "domain.delete", { "domain", "deleted" } },
	{ "domain.definition.update", kDomainUpdated },
	{ "domain.business.assign", kDomainUpdated },
	{ "domain.requirement.link", kDomainUpdated },
} };
}

std::optional<EventType> management_audit_action(std::string_view action) {
	for (const auto& [name, type] : kPublished)
		if (name == action) return type;
	return std::nullopt;
}

}
