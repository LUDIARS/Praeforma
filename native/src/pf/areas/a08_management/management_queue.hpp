// Domain: management-events
#pragma once
//管理イベントの送信待ち (server/src/lib/management-event-queue.ts)。メモリだけに持ち、停止で残りは捨てる
//  1 件ずつ送る。同じ event_key は 1 件。最大 1000 件。失敗は 5 秒から倍々で 5 分まで待って同じ内容を送り直す
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "pf/areas/a08_management/management_event.hpp"

namespace pf::management {

//Thread-safety: thread-safe (after と now はロックの中で呼ぶ。その中から呼び返さない)
class ManagementEventQueue : public std::enable_shared_from_this<ManagementEventQueue> {
public:
	using Clock = std::chrono::steady_clock;
	struct Hooks {
		std::function<Delivery(const ManagementEvent&, const portus::FetchCancelFlag&)> send;
		//delay 後に別スレッドで 1 回動かす。戻り値で取り消す (Runtime::after)
		std::function<std::function<void()>(std::chrono::milliseconds, std::function<void()>)> after;
		std::function<void(const std::string&)> warn;
		std::function<Clock::time_point()> now = [] { return Clock::now(); };
	};
	static constexpr std::size_t kMaxPending = 1000;

	explicit ManagementEventQueue(Hooks hooks) : hooks_(std::move(hooks)) {}

	void enqueue(ManagementEvent event);
	void close();	//送っている最中のものも打ち切る

private:
	struct Pending {
		ManagementEvent event;
		Clock::time_point ready_at;
		std::chrono::milliseconds retry_delay;
	};
	Pending* next();		//いちばん早く送れるもの (同じなら先に入れたもの)
	void schedule();		//mutex_ を持って呼ぶ
	void deliver();

	Hooks hooks_;
	std::mutex mutex_;
	std::vector<Pending> pending_;	//入れた順
	std::function<void()> cancel_timer_;
	const std::shared_ptr<std::atomic<bool>> closed_ = std::make_shared<std::atomic<bool>>(false);
	bool sending_ = false;
};

}
