// Domain: concept-sheet
#include "pf/areas/a03_concept_sheets/jobs.hpp"

#include <chrono>
#include <cstdio>
#include <optional>

#include "pf/db/rows.hpp"
#include "pf/http/app_error.hpp"

namespace pf::concept_sheets {

namespace {
constexpr int kMaxParallel = 2;
}

std::int64_t system_now_ms() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

Json Jobs::get(const std::string& project_id) const {
	std::lock_guard lock(mutex_);
	const auto it = jobs_.find(project_id);
	return it == jobs_.end() ? Json(nullptr) : it->second;
}

Jobs::Slot Jobs::start(const std::string& project_id, const std::string& sheet_id, const std::string& trigger) {
	std::lock_guard lock(mutex_);
	int running = 0;
	bool mine = false;
	for (const auto& [id, job] : jobs_) {
		if (job.at("state") != "running") continue;
		++running;
		mine = mine || id == project_id;
	}
	if (mine || running >= kMaxParallel) throw http::AppError("concept_sheet_generation_busy", 429);
	Slot slot{ project_id, sheet_id, trigger, db::iso_from_ms(now_ms_()) };
	jobs_[project_id] = Json{ { "sheetId", sheet_id }, { "trigger", trigger }, { "state", "running" }, { "startedAt", slot.started_at } };
	return slot;
}

void Jobs::run(const Slot& slot, const std::function<void()>& task) noexcept {
	std::optional<std::string> failure;
	try {
		task();
	} catch (const Cancelled&) {
	} catch (const http::AppError& e) {
		failure = e.error();
	} catch (const std::exception& e) {
		//想定外の失敗だけを記録する (AppError は状態として画面に返る)。材料や生成物はログに出さない
		std::fprintf(stderr, "[concept-sheet] generation failed for %s: %s\n", slot.sheet_id.c_str(), e.what());
		failure = "concept_sheet_generation_failed";
	}
	std::lock_guard lock(mutex_);
	if (!failure) {
		jobs_.erase(slot.project_id);
		return;
	}
	jobs_[slot.project_id] = Json{ { "sheetId", slot.sheet_id }, { "trigger", slot.trigger }, { "state", "failed" },
		{ "startedAt", slot.started_at }, { "finishedAt", db::iso_from_ms(now_ms_()) }, { "error", *failure } };
}

void Jobs::release(const Slot& slot) {
	std::lock_guard lock(mutex_);
	jobs_.erase(slot.project_id);
}

}
