#pragma once
//起動時に始めて停止時に畳む背景処理の置き場 (index.ts の setInterval・httpServer.on('close') に当たる)
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "portus/event_loop.hpp"
#include "portus/http.hpp"
#include "portus/thread_pool.hpp"

namespace pf {

class Runtime {
public:
	Runtime(portus::EventLoop& loop, std::size_t background_threads = 4);
	~Runtime();	//stop と同じ
	Runtime(const Runtime&) = delete;
	Runtime& operator=(const Runtime&) = delete;

	portus::EventLoop& loop() { return loop_; }
	//Portus の部品 (PasetoKeyRefresher など) に渡す用。普段は submit / every / after を使う。stop の後は触らない
	portus::ThreadPool& pool() { return *pool_; }

	//背景用のスレッドで 1 回動かす (HTTP のワーカーを塞がない)。待ち行列が満杯か停止後なら false
	//  例外は名前を付けてログに出し、外へは出さない
	bool submit(std::string name, std::function<void()> task);
	//interval ごとに背景用のスレッドで動かす。前の回が終わっていなければ、その回は飛ばす。run_now なら最初の 1 回をすぐ動かす
	void every(std::string name, std::chrono::milliseconds interval, std::function<void()> task, bool run_now = false);
	//delay 後に 1 回動かす。戻り値で取り消せる (終わった後・停止後に呼んでもよい)
	std::function<void()> after(std::string name, std::chrono::milliseconds delay, std::function<void()> task);
	//停止時に呼ぶ (登録と逆の順)。長い処理へ打ち切りを知らせるのに使う
	void on_stop(std::function<void()> cleanup);

	//タイマーを止め、on_stop を呼び、動いている仕事の終わりを待つ。loop.run() が戻った後に呼ぶ。2 回目以降は何もしない
	void stop();

private:
	struct State;
	portus::EventLoop& loop_;
	std::shared_ptr<State> state_;
	std::unique_ptr<portus::ThreadPool> pool_;
};

}
