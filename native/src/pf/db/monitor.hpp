// Domain: native-server
#pragma once
//DB に届くかを、裏のスレッドで定期に確かめる。死活確認は結果を読むだけにして、DB の遅れを持ち込まない (AIFormat RULE_SRE.md §2.2)

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace pf::db {

//Thread-safety: thread-safe (reachable は atomic。url_ と interval_ は作った後に変えない)
class Monitor {
public:
	//作った時点では届くものとする (起動時に繋がった後で作る)
	explicit Monitor(std::string url, std::chrono::milliseconds interval = std::chrono::seconds(5));
	~Monitor();	//確かめている途中なら、その 1 回の期限 (2 秒) まで待つ
	Monitor(const Monitor&) = delete;
	Monitor& operator=(const Monitor&) = delete;

	bool reachable() const { return reachable_.load(); }

private:
	void run();

	const std::string url_;
	const std::chrono::milliseconds interval_;
	std::atomic<bool> reachable_{ true };
	std::mutex mutex_;
	std::condition_variable wake_;
	bool stop_ = false;	//mutex_ で守る
	std::thread thread_;	//最後に作る (上の値を使うため)
};

}
