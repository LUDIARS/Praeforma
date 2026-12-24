// Domain: concept-sheet
#pragma once
//企画概要書の自動更新の予約 (lib/concept-sheet-auto-update.ts、PF-CS-11)。
//材料が変わったプロジェクトを予約し、最後の変更から静かな時間が過ぎたら、古くなったシートを 1 枚ずつ作り直す。
//  - 生成の枠 (Jobs) が埋まっていれば、静かな時間をもう一度待つ
//  - 失敗したシートは、次の変更まで作り直さない
//  - 予約はメモリだけに持つ。起動時に reschedule_outdated で予約し直す
//どのスレッドから呼んでもよい。findTargets・regenerate は timers が呼んだスレッドで動く
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "pf/areas/a03_concept_sheets/jobs.hpp"

namespace pf::concept_sheets {

constexpr std::chrono::milliseconds kAutoUpdateQuiet = std::chrono::minutes(10);

struct AutoUpdaterDeps {
	Jobs* jobs = nullptr;
	//そのプロジェクトの、自動更新 ON で古くなったシート (古く作った順)
	std::function<std::vector<std::string>(const std::string& project_id)> find_targets;
	//自動更新 ON で古くなったシートを持つプロジェクト
	std::function<std::vector<std::string>()> find_outdated_projects;
	//1 枚を作り直して新しい版にする
	std::function<void(const std::string& project_id, const std::string& sheet_id)> regenerate;
	//delay 後に 1 回呼び、戻り値で取り消す (Runtime::after)
	std::function<std::function<void()>(std::chrono::milliseconds delay, std::function<void()> fn)> set_timer;
	std::chrono::milliseconds quiet = kAutoUpdateQuiet;
	std::function<std::int64_t()> now_ms = system_now_ms;
	std::function<void(const std::string&)> warn;	//無ければ標準エラー
};

//Thread-safety: thread-safe (set_timer はロックの中で呼ぶ。その中から呼び返さない)
class AutoUpdater : public std::enable_shared_from_this<AutoUpdater> {
public:
	static std::shared_ptr<AutoUpdater> create(AutoUpdaterDeps deps) { return std::shared_ptr<AutoUpdater>(new AutoUpdater(std::move(deps))); }

	//材料が変わった。予約を最後の変更から数え直す
	void notify_change(const std::string& project_id);
	//予約している時刻 (ISO)。無ければ空
	std::optional<std::string> scheduled_at(const std::string& project_id) const;
	void reschedule_outdated();
	//すべての予約を解除し、以後は予約しない
	void stop();

private:
	explicit AutoUpdater(AutoUpdaterDeps deps);
	struct Reservation {
		std::uint64_t token = 0;
		std::function<void()> cancel;
		std::string due_at;
	};
	void arm_locked(const std::string& project_id);
	void fire(const std::string& project_id);

	AutoUpdaterDeps deps_;
	mutable std::mutex mutex_;
	bool stopped_ = false;
	std::uint64_t next_token_ = 0;
	std::map<std::string, Reservation> scheduled_;
	//変更の通し番号。失敗の記録と比べ、次の変更が来たら作り直しを再開する
	std::map<std::string, std::uint64_t> changes_;
	std::map<std::string, std::map<std::string, std::uint64_t>> failed_;
};

}
