// Domain: concept-sheet
#include "pf/events/material.hpp"

#include <array>
#include <cstdio>
#include <memory>
#include <mutex>
#include <utility>

namespace pf::events {

namespace {
std::mutex g_mutex;
std::shared_ptr<const MaterialListener> g_listener;

struct MaterialRoute {
	std::string_view method;
	std::string_view tail;	//"/api/projects/{pid}" の後ろ
	bool has_id;			//後ろに変数が 1 段続く
};
//native-forward.ts の MATERIAL_CHANGE_ROUTES と同じ
constexpr std::array<MaterialRoute, 9> kRoutes{ {
	{ "POST", "/specs", false },
	{ "PATCH", "/specs", true },
	{ "DELETE", "/specs", true },
	{ "POST", "/constraints", false },
	{ "PUT", "/constraints", true },
	{ "DELETE", "/constraints", true },
	{ "PUT", "/ux-goal", false },
	{ "PUT", "/visuals", true },
	{ "DELETE", "/visuals", true },
} };
}

void set_material_listener(MaterialListener listener) {
	auto held = listener ? std::make_shared<const MaterialListener>(std::move(listener)) : nullptr;
	std::lock_guard lock(g_mutex);
	g_listener = std::move(held);
}

void notify_material_change(const std::string& project_id) {
	std::shared_ptr<const MaterialListener> held;
	{
		std::lock_guard lock(g_mutex);
		held = g_listener;
	}
	if (!held) return;
	try {
		(*held)(project_id);
	} catch (const std::exception& e) {
		std::fprintf(stderr, "[concept-sheet] material change was not scheduled: %s\n", e.what());
	}
}

bool is_material_route(std::string_view method, std::string_view route_path) {
	constexpr std::string_view base = "/api/projects/{pid}";
	if (!route_path.starts_with(base)) return false;
	const std::string_view rest = route_path.substr(base.size());
	for (const auto& route : kRoutes) {
		if (route.method != method || !rest.starts_with(route.tail)) continue;
		const std::string_view after = rest.substr(route.tail.size());
		if (!route.has_id && after.empty()) return true;
		//"/{x}" の 1 段だけ
		if (route.has_id && after.starts_with("/{") && after.ends_with("}") && after.find('/', 1) == std::string_view::npos) return true;
	}
	return false;
}

}
