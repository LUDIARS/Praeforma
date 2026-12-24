// Domain: concept-sheet
#pragma once
//企画概要書の生成の枠と状態 (lib/concept-sheet-jobs.ts)。プロセスのメモリだけに持つ。
//全体で同時に 2 本、同じ project は 1 本。人の作り直し (manual) と自動更新 (auto) は同じ枠を使う
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>

#include "lapilli/json.hpp"

namespace pf::concept_sheets {

using lapilli::Json;

//サーバの停止で打ち切った。失敗として残さない
class Cancelled : public std::runtime_error {
public:
	Cancelled() : std::runtime_error("concept sheet generation cancelled") {}
};

std::int64_t system_now_ms();

//Thread-safety: thread-safe
class Jobs {
public:
	struct Slot {
		std::string project_id, sheet_id, trigger, started_at;
	};
	explicit Jobs(std::function<std::int64_t()> now_ms = system_now_ms) : now_ms_(std::move(now_ms)) {}

	//最新の生成 (走っている / 失敗した)。無ければ null。成功したものは残さない
	Json get(const std::string& project_id) const;
	//枠を取る。埋まっていれば 429 concept_sheet_generation_busy。取ったら run か release を必ず 1 回呼ぶ
	Slot start(const std::string& project_id, const std::string& sheet_id, const std::string& trigger);
	//取った枠で task を動かし、結果を状態に残す。例外は外へ出さない
	void run(const Slot& slot, const std::function<void()>& task) noexcept;
	//動かさずに枠を返す (背景用のスレッドへ渡せなかったとき)
	void release(const Slot& slot);

private:
	std::function<std::int64_t()> now_ms_;
	mutable std::mutex mutex_;
	std::map<std::string, Json> jobs_;
};

}
