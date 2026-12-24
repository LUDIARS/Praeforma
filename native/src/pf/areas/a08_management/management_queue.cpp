// Domain: management-events
#include "pf/areas/a08_management/management_queue.hpp"

#include <algorithm>
#include <utility>

namespace pf::management {

using namespace std::chrono_literals;

namespace {
constexpr std::chrono::milliseconds kRetryInitial = 5s;
constexpr std::chrono::milliseconds kRetryMax = 5min;
}

void ManagementEventQueue::enqueue(ManagementEvent event) {
	bool full = false;
	{
		std::lock_guard lock(mutex_);
		if (*closed_) return;
		for (const Pending& p : pending_)
			if (p.event.event_key == event.event_key) return;
		full = pending_.size() >= kMaxPending;
		if (!full) {
			pending_.push_back({ std::move(event), hooks_.now(), kRetryInitial });
			schedule();
		}
	}
	if (full) hooks_.warn("queue is full; a management event was dropped");
}

void ManagementEventQueue::close() {
	std::lock_guard lock(mutex_);
	*closed_ = true;
	if (cancel_timer_) cancel_timer_();
	cancel_timer_ = nullptr;
	pending_.clear();
}

ManagementEventQueue::Pending* ManagementEventQueue::next() {
	const auto it = std::min_element(pending_.begin(), pending_.end(), [](const Pending& a, const Pending& b) { return a.ready_at < b.ready_at; });
	return it == pending_.end() ? nullptr : &*it;
}

void ManagementEventQueue::schedule() {
	if (sending_ || *closed_) return;
	if (cancel_timer_) cancel_timer_();
	cancel_timer_ = nullptr;
	const Pending* entry = next();
	if (!entry) return;
	const auto wait = std::chrono::ceil<std::chrono::milliseconds>(entry->ready_at - hooks_.now());
	cancel_timer_ = hooks_.after(std::max(wait, 0ms), [weak = weak_from_this()] {
		if (const auto self = weak.lock()) self->deliver();
	});
}

void ManagementEventQueue::deliver() {
	ManagementEvent event;
	{
		std::lock_guard lock(mutex_);
		//取り消しと入れ違いに動いたタイマーは、ここで何もせずに終わる
		if (sending_ || *closed_) return;
		const Pending* entry = next();
		if (!entry) return;
		if (entry->ready_at > hooks_.now()) return schedule();
		event = entry->event;
		sending_ = true;
	}
	Delivery result = Delivery::retry;
	try {
		result = hooks_.send(event, closed_);
	} catch (const std::exception&) {
		//送る側は投げない約束だが、投げても送信を止めない
	}
	{
		std::lock_guard lock(mutex_);
		sending_ = false;
		if (*closed_) return;
		const auto it = std::find_if(pending_.begin(), pending_.end(), [&](const Pending& p) { return p.event.event_key == event.event_key; });
		if (it != pending_.end()) {
			if (result == Delivery::retry) {
				it->ready_at = hooks_.now() + it->retry_delay;
				it->retry_delay = std::min(it->retry_delay * 2, kRetryMax);
			} else {
				pending_.erase(it);
			}
		}
		schedule();
	}
	if (result == Delivery::refused) hooks_.warn("Concordia refused a management event");
}

}
