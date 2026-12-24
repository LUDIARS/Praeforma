// Domain: acceptance-tracking
#include "pf/areas/a10_acceptance_events/snapshot_git.hpp"

#include <algorithm>
#include <chrono>
#include <optional>

#include "lapilli/process.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a10_acceptance_events/snapshot_files.hpp"
#include "pf/http/app_error.hpp"
#include "pf/runtime/runtime.hpp"

namespace pf::branch_snapshot {

using http::AppError;

namespace {

constexpr std::size_t kMaxOutput = 64 * 1024 * 1024;
constexpr std::size_t kMaxFiles = 64;

//標準出力。起動できない・0 以外で終わる・30 秒を超える・64 MiB を超えるは、どれも空 (Node 版の execFile の error)
std::optional<std::string> git(const std::filesystem::path& repo_dir, std::vector<std::string> args) {
	const std::u8string dir = repo_dir.u8string();
	lapilli::process::Spec spec;
	spec.argv = { "git", "-C", std::string(dir.begin(), dir.end()) };
	for (std::string& arg : args) spec.argv.push_back(std::move(arg));
	spec.timeout = std::chrono::seconds(30);
	spec.max_stdout = kMaxOutput;
	spec.max_stderr = kMaxOutput;
	const auto result = lapilli::process::run(spec, stop_flag().get());
	if (!result.ok()) return std::nullopt;
	return lapilli::text::sanitize_utf8(result.out);
}

///^[0-9a-f]{40,64}$/
bool is_commit(std::string_view s) {
	return s.size() >= 40 && s.size() <= 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

}

std::vector<BranchHead> parse_branch_list(std::string_view out) {
	std::vector<BranchHead> branches;
	for (const std::string& raw : lapilli::text::split(out, '\n')) {
		const std::string line = lapilli::text::js_trim(raw);
		if (line.empty()) continue;
		std::vector<std::string> fields = lapilli::text::split(line, '\t');
		fields.resize(std::max<std::size_t>(fields.size(), 3));
		if (!fields[0].empty() && is_commit(fields[1])) branches.push_back({ fields[0], fields[1], fields[2] });
	}
	return branches;
}

std::vector<BranchHead> list_branches(const std::filesystem::path& repo_dir) {
	const auto out = git(repo_dir, { "for-each-ref", "--sort=-committerdate", "--count=50",
		"--format=%(refname:short)%09%(objectname)%09%(committerdate:iso-strict)", "refs/heads" });
	if (!out) throw AppError::internal("git_failed:for-each-ref");
	return parse_branch_list(*out);
}

std::map<std::string, std::string> read_snapshot_at(const std::filesystem::path& repo_dir, const std::string& commit) {
	if (!is_commit(commit)) throw AppError::bad_request("invalid_commit");
	const auto listed = git(repo_dir, { "ls-tree", "-r", "--name-only", commit, "--", std::string(snapshot_dir) + "/" });
	if (!listed) throw AppError::internal("git_failed:ls-tree");
	std::map<std::string, std::string> files;
	std::size_t count = 0;
	for (const std::string& path : lapilli::text::split(*listed, '\n')) {
		if (path.empty()) continue;
		if (++count > kMaxFiles) break;
		if (auto content = git(repo_dir, { "show", commit + ":" + path })) files[path] = std::move(*content);
	}
	return files;
}

}
