// Domain: native-server
#pragma once
//起動時に始めて停止時に畳む背景処理の置き場 (index.ts の setInterval・httpServer.on('close') に当たる)
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "portus/event_loop.hpp"
#include "portus/http.hpp"
#include "portus/thread_pool.hpp"

namespace pf {

//プロセスの停止の印。main がループを抜けた直後、HTTP の仕事の終わりを待つ前に立てる。外の応答や子プロセスを待つ所はこれで打ち切る
const std::shared_ptr<std::atomic<bool>>& stop_flag();

class Runtime {
public:
	//長く塞ぐ仕事 (企画概要書の生成 2 本・Notion 同期・Cc の取り込み) と、待たせたくない仕事 (共同編集・管理イベント) が同じスレッドを使う
	Runtime(portus::EventLoop& loop, std::size_t background_threads = 16);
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
	//delay 後に 1 回動かす (待ち行列が満杯なら、空くまで掛け直す)。戻り値で取り消せる (終わった後・停止後に呼んでもよい)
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
