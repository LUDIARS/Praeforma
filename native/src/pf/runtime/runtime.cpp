// Domain: native-server
#include "pf/runtime/runtime.hpp"

#include <algorithm>
#include <atomic>
#include <climits>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <vector>

namespace pf {

struct Runtime::State {
	std::mutex mutex;
	bool stopped = false;
	std::vector<std::uint64_t> repeating;
	std::vector<std::function<void()>> cleanups;
};

namespace {

//背景の待ち行列が満杯のとき、入れ直すまでの時間
constexpr int queue_retry_ms = 200;

int timer_ms(std::chrono::milliseconds value) {
	if (value.count() < 0 || value.count() > INT_MAX) throw std::invalid_argument("timer interval out of range");
	return static_cast<int>(value.count());
}

void run_named(const std::string& name, const std::function<void()>& task) {
	try {
		task();
	} catch (const std::exception& e) {
		std::fprintf(stderr, "[%s] background task failed: %s\n", name.c_str(), e.what());
	}
}

}

const std::shared_ptr<std::atomic<bool>>& stop_flag() {
	static const auto flag = std::make_shared<std::atomic<bool>>(false);
	return flag;
}

Runtime::Runtime(portus::EventLoop& loop, std::size_t background_threads)
	: loop_(loop), state_(std::make_shared<State>()), pool_(std::make_unique<portus::ThreadPool>(background_threads)) {}

Runtime::~Runtime() { stop(); }

bool Runtime::submit(std::string name, std::function<void()> task) {
	std::lock_guard lock(state_->mutex);
	if (state_->stopped) return false;
	return pool_->submit([name = std::move(name), task = std::move(task)] { run_named(name, task); });
}

void Runtime::every(std::string name, std::chrono::milliseconds interval, std::function<void()> task, bool run_now) {
	const int ms = timer_ms(interval);
	if (ms < 1) throw std::invalid_argument("timer interval out of range");
	auto running = std::make_shared<std::atomic<bool>>(false);
	auto tick = [this, name = std::move(name), running, task = std::move(task)] {
		if (running->exchange(true)) return;
		const bool accepted = submit(name, [running, task] {
			struct Release {
				std::atomic<bool>& flag;
				~Release() { flag = false; }
			} release{ *running };
			task();
		});
		if (!accepted) *running = false;
	};
	if (run_now) tick();
	//タイマーはループのスレッドだけが触る。ループが動く前・止まった後は積むだけにする (dispatch だと呼んだスレッドで触ってしまう)
	loop_.post([this, state = state_, ms, tick = std::move(tick)] {
		std::lock_guard lock(state->mutex);
		if (state->stopped) return;
		state->repeating.push_back(loop_.set_timer(ms, tick, true));
	});
}

std::function<void()> Runtime::after(std::string name, std::chrono::milliseconds delay, std::function<void()> task) {
	const int ms = timer_ms(delay);
	auto cancelled = std::make_shared<std::atomic<bool>>(false);
	auto fire = std::make_shared<std::function<void()>>();
	*fire = [this, state = state_, cancelled, name = std::move(name), task = std::move(task), weak = std::weak_ptr(fire)] {
		{
			std::lock_guard lock(state->mutex);
			if (state->stopped) return;
		}
		if (*cancelled) return;
		const bool accepted = submit(name, [cancelled, task] {
			if (!*cancelled) task();
		});
		if (!accepted) loop_.set_timer(queue_retry_ms, [self = weak.lock()] { (*self)(); });
	};
	loop_.post([&loop = loop_, ms, fire = std::move(fire)] { loop.set_timer(ms, [fire] { (*fire)(); }); });
	return [cancelled] { *cancelled = true; };
}

void Runtime::on_stop(std::function<void()> cleanup) {
	std::lock_guard lock(state_->mutex);
	state_->cleanups.push_back(std::move(cleanup));
}

void Runtime::stop() {
	std::vector<std::uint64_t> timers;
	std::vector<std::function<void()>> cleanups;
	{
		std::lock_guard lock(state_->mutex);
		if (state_->stopped) return;
		state_->stopped = true;
		timers.swap(state_->repeating);
		cleanups.swap(state_->cleanups);
	}
	loop_.dispatch_sync([&] { for (const auto id : timers) loop_.cancel_timer(id); });
	std::reverse(cleanups.begin(), cleanups.end());
	for (const auto& cleanup : cleanups) run_named("stop", cleanup);
	pool_.reset();	//受け付け済みの仕事の終わりを待つ
}

}
