// Domain: concept-sheet
#include "pf/areas/a03_concept_sheets/auto_update.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "pf/db/rows.hpp"
#include "pf/http/app_error.hpp"

namespace pf::concept_sheets {

AutoUpdater::AutoUpdater(AutoUpdaterDeps deps) : deps_(std::move(deps)) {
	if (!deps_.warn) deps_.warn = [](const std::string& message) { std::fprintf(stderr, "%s\n", message.c_str()); };
}

void AutoUpdater::notify_change(const std::string& project_id) {
	std::lock_guard lock(mutex_);
	++changes_[project_id];
	arm_locked(project_id);
}

std::optional<std::string> AutoUpdater::scheduled_at(const std::string& project_id) const {
	std::lock_guard lock(mutex_);
	const auto it = scheduled_.find(project_id);
	return it == scheduled_.end() ? std::nullopt : std::optional(it->second.due_at);
}

void AutoUpdater::reschedule_outdated() {
	for (const std::string& project_id : deps_.find_outdated_projects()) {
		std::lock_guard lock(mutex_);
		arm_locked(project_id);
	}
}

void AutoUpdater::stop() {
	std::lock_guard lock(mutex_);
	stopped_ = true;
	for (const auto& [id, reservation] : scheduled_) reservation.cancel();
	scheduled_.clear();
}

void AutoUpdater::arm_locked(const std::string& project_id) {
	if (stopped_) return;
	if (const auto it = scheduled_.find(project_id); it != scheduled_.end()) it->second.cancel();
	const std::uint64_t token = ++next_token_;
	auto cancel = deps_.set_timer(deps_.quiet, [weak = weak_from_this(), project_id, token] {
		const auto self = weak.lock();
		if (!self) return;
		{
			//取り消しと行き違いで動き出した古い予約は無視する
			std::lock_guard lock(self->mutex_);
			const auto it = self->scheduled_.find(project_id);
			if (it == self->scheduled_.end() || it->second.token != token) return;
			self->scheduled_.erase(it);
		}
		self->fire(project_id);
	});
	scheduled_[project_id] = { token, std::move(cancel), db::iso_from_ms(deps_.now_ms() + deps_.quiet.count()) };
}

void AutoUpdater::fire(const std::string& project_id) {
	//古いシートを 1 枚作り直し、終われば次へ進む
	for (;;) {
		std::uint64_t seq = 0;
		{
			std::lock_guard lock(mutex_);
			if (stopped_) return;
			if (const auto it = changes_.find(project_id); it != changes_.end()) seq = it->second;
		}
		std::vector<std::string> targets;
		try {
			targets = deps_.find_targets(project_id);
		} catch (const std::exception& e) {
			deps_.warn("[concept-sheet] auto-update lookup failed for " + project_id + ": " + e.what());
			return;
		}
		std::string sheet_id;
		{
			std::lock_guard lock(mutex_);
			const auto skipped = failed_.find(project_id);
			const auto target = std::find_if(targets.begin(), targets.end(), [&](const std::string& id) {
				if (skipped == failed_.end()) return true;
				const auto it = skipped->second.find(id);
				return it == skipped->second.end() || it->second != seq;
			});
			if (target == targets.end() || stopped_) return;
			sheet_id = *target;
		}
		Jobs::Slot slot;
		try {
			slot = deps_.jobs->start(project_id, sheet_id, "auto");
		} catch (const http::AppError&) {
			//人の作り直しや別の生成で枠が埋まっている。静かな時間をもう一度待ってから試す
			std::lock_guard lock(mutex_);
			if (!scheduled_.contains(project_id)) arm_locked(project_id);
			return;
		}
		deps_.jobs->run(slot, [&] {
			try {
				deps_.regenerate(project_id, sheet_id);
			} catch (const Cancelled&) {
				throw;
			} catch (...) {
				std::lock_guard lock(mutex_);
				failed_[project_id][sheet_id] = seq;
				throw;
			}
		});
		//走っている間に変更が来ていれば、その予約 (静かな時間の後) に任せる
		std::lock_guard lock(mutex_);
		if (scheduled_.contains(project_id)) return;
	}
}

}
