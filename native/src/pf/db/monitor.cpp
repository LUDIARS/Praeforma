// Domain: native-server
#include "pf/db/monitor.hpp"

#include <cstdio>
#include <utility>

#include "pf/db/pg.hpp"

namespace pf::db {

Monitor::Monitor(std::string url, std::chrono::milliseconds interval)
	: url_(std::move(url)), interval_(interval), thread_([this] { run(); }) {}

Monitor::~Monitor() {
	{
		std::lock_guard lock(mutex_);
		stop_ = true;
	}
	wake_.notify_all();
	thread_.join();
}

void Monitor::run() {
	std::unique_lock lock(mutex_);
	while (!wake_.wait_for(lock, interval_, [this] { return stop_; })) {
		lock.unlock();
		const bool now = ping(url_);
		if (reachable_.exchange(now) != now) std::fprintf(stderr, "[db] %s\n", now ? "reachable again" : "not reachable");
		lock.lock();
	}
}

}
