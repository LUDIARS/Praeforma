// Domain: management-events
#include "pf/events/management.hpp"

#include <cstdio>
#include <memory>
#include <mutex>
#include <utility>

namespace pf::events {

namespace {
std::mutex g_mutex;
std::shared_ptr<const ManagementSink> g_sink;

std::shared_ptr<const ManagementSink> sink() {
	std::lock_guard lock(g_mutex);
	return g_sink;
}
}

void set_management_sink(ManagementSink next) {
	auto held = next ? std::make_shared<const ManagementSink>(std::move(next)) : nullptr;
	std::lock_guard lock(g_mutex);
	g_sink = std::move(held);
}

bool management_enabled() { return sink() != nullptr; }

void publish_management_change(const ManagementChange& change) {
	const auto held = sink();
	if (!held) return;
	try {
		(*held)(change);
	} catch (const std::exception&) {
		std::fprintf(stderr, "[cc-management-events] could not enqueue a saved change\n");
	}
}

}
