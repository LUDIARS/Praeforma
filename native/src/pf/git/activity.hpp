// Domain: spec-authoring
#pragma once
//プロジェクトごとの最後の git 更新時刻 (server/src/lib/project-git-activity.ts の移植)。
//リポジトリの置き場所 (root) の直下だけを見て、プロジェクト名 (または anatomiaRepo) と同じ名前のディレクトリを使う。
//git は起動せず HEAD の reflog の末尾を読む
#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "pf/config.hpp"

namespace pf::git {

//reflog の行から、checkout 以外で HEAD が進んだ最後の時刻の epoch ms (lastUpdateFromReflog)。
//無ければ空。時刻が Date の範囲を超える行に当たれば std::range_error (Node は toISOString が投げる)
std::optional<std::int64_t> last_update_from_reflog(std::string_view text);

//リポジトリの最後の git 更新時刻 (epoch ms)。読めなければ空 (readLastCommitAt)
std::optional<std::int64_t> read_last_commit_at(const std::filesystem::path& repo_dir);

//root 直下の git リポジトリを、toLowerCase した名前で引ける形にする (listRepoDirs)
std::map<std::string, std::filesystem::path> list_repo_dirs(const std::filesystem::path& root);

struct Project {
	std::string id;
	std::string name;
	std::optional<std::string> anatomia_repo;
};

//プロジェクト名、なければ anatomiaRepo で照合する (repoDirOf)
std::optional<std::filesystem::path> repo_dir_of(const Project& project, const std::map<std::string, std::filesystem::path>& dirs);

//PRAEFORMA_GIT_REPOS_ROOT、なければ Pf リポジトリの親 (defaultReposRoot)
std::filesystem::path default_repos_root(const EnvLookup& env, const std::filesystem::path& repo_root);

using LastCommitReader = std::function<std::optional<std::int64_t>(const std::filesystem::path&)>;

//最新の更新時刻を TTL (60 秒) の間だけ覚えておく。同時の問い合わせは 1 回の読み取りにまとめる (ProjectGitActivity)
//Thread-safety: thread-safe (reader と now はロックの中で呼ぶ。その中から呼び返さない)
class ProjectGitActivity {
public:
	using Clock = std::chrono::steady_clock;

	explicit ProjectGitActivity(std::filesystem::path root, LastCommitReader reader = read_last_commit_at,
		Clock::duration ttl = std::chrono::seconds(60), std::function<Clock::time_point()> now = Clock::now);

	//プロジェクト id → 最新の更新時刻 (リポジトリが無い・読めないプロジェクトは空)
	std::map<std::string, std::optional<std::int64_t>> lookup(const std::vector<Project>& projects);

private:
	std::filesystem::path root_;
	LastCommitReader reader_;
	Clock::duration ttl_;
	std::function<Clock::time_point()> now_;
	std::mutex mutex_;
	bool cached_ = false;
	Clock::time_point at_;
	std::map<std::string, std::filesystem::path> dirs_;
	std::map<std::filesystem::path, std::optional<std::int64_t>> by_dir_;
};

}
