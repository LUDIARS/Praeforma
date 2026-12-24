// Domain: spec-authoring
#include "pf/git/activity.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <system_error>

#include "lapilli/fs.hpp"
#include "lapilli/js_math.hpp"
#include "lapilli/text.hpp"
#include "pf/text/js_lower.hpp"
#include "pf/text/js_space.hpp"

namespace pf::git {

namespace fs = std::filesystem;
using pf::text::is_js_space;

namespace {

//reflog の末尾だけを読む (長く使ったリポジトリでも読み取り量を抑える)
constexpr std::uintmax_t kReflogTailBytes = 64 * 1024;

//JS の正規表現の . が当たらない行終端
bool is_line_terminator(char32_t c) { return c == 0x0A || c == 0x0D || c == 0x2028 || c == 0x2029; }

bool is_ascii_digit(char32_t c) { return c >= '0' && c <= '9'; }

//Buffer.toString('utf8') と同じく、壊れた並びは U+FFFD にしてからコードポイントにする
std::u32string code_points(std::string_view utf8) {
	const std::u16string s = lapilli::text::to_utf16(lapilli::text::sanitize_utf8(utf8));
	std::u32string out;
	out.reserve(s.size());
	for (std::size_t i = 0; i < s.size(); ++i) {
		const char16_t c = s[i];
		if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
			out.push_back(0x10000 + ((char32_t(c) - 0xD800) << 10) + (char32_t(s[i + 1]) - 0xDC00));
			++i;
		} else {
			out.push_back(c);
		}
	}
	return out;
}

std::string to_utf8(std::u32string_view cps) {
	std::u16string s;
	for (char32_t cp : cps) {
		if (cp >= 0x10000) {
			cp -= 0x10000;
			s.push_back(char16_t(0xD800 + (cp >> 10)));
			s.push_back(char16_t(0xDC00 + (cp & 0x3FF)));
		} else {
			s.push_back(char16_t(cp));
		}
	}
	return lapilli::text::to_utf8(s);
}

bool starts_with(std::u32string_view s, std::u32string_view prefix) { return s.substr(0, prefix.size()) == prefix; }

//1 行に /\s(\d{9,})\s[+-]\d{4}\t(.*)$/ を当てる。当たれば (数字, 残り)
std::optional<std::pair<std::u32string, std::u32string>> match_reflog_line(std::u32string_view line) {
	const std::size_t n = line.size();
	for (std::size_t i = 0; i < n; ++i) {
		if (!is_js_space(line[i])) continue;
		std::size_t j = i + 1;
		while (j < n && is_ascii_digit(line[j])) ++j;
		//\d{9,} は欲張りで、後ろの \s に数字は当たらないので戻しても当たらない
		const std::size_t digits = j - (i + 1);
		if (digits < 9 || j >= n || !is_js_space(line[j])) continue;
		std::size_t k = j + 1;
		if (k >= n || (line[k] != '+' && line[k] != '-')) continue;
		++k;
		bool ok = k + 4 <= n;
		for (std::size_t d = 0; ok && d < 4; ++d) ok = is_ascii_digit(line[k + d]);
		if (!ok) continue;
		k += 4;
		if (k >= n || line[k] != '\t') continue;
		++k;
		const std::u32string_view rest = line.substr(k);
		if (std::any_of(rest.begin(), rest.end(), is_line_terminator)) continue;
		return std::pair{ std::u32string(line.substr(i + 1, digits)), std::u32string(rest) };
	}
	return std::nullopt;
}

//new Date(ms) の範囲 (TimeClip)
constexpr double kMaxTime = 8.64e15;

///^gitdir:\s*(.+)$/m の 1 番目の組 (trim 前)。当たらなければ空
std::optional<std::u32string> match_gitdir(std::u32string_view text) {
	static constexpr std::u32string_view key = U"gitdir:";
	const std::size_t n = text.size();
	for (std::size_t start = 0; start <= n; ++start) {
		if (start > 0 && !is_line_terminator(text[start - 1])) continue;
		if (text.substr(start, key.size()) != key) continue;
		const std::size_t ws = start + key.size();
		std::size_t e = ws;
		while (e < n && is_js_space(text[e])) ++e;
		if (e < n) {
			//空白でない文字は行終端でもないので、.+ は行の終わりまで
			std::size_t end = e;
			while (end < n && !is_line_terminator(text[end])) ++end;
			return std::u32string(text.substr(e, end - e));
		}
		//空白が終わりまで続いた: \s* を戻して、行終端でない最後の空白から .+ を当てる
		for (std::size_t k = e; k > ws; --k) {
			if (is_line_terminator(text[k - 1])) continue;
			std::size_t end = k - 1;
			while (end < n && !is_line_terminator(text[end])) ++end;
			return std::u32string(text.substr(k - 1, end - (k - 1)));
		}
	}
	return std::nullopt;
}

//path.resolve: 絶対パスにし、. と .. を解き、末尾の区切りを落とす (シンボリックリンクは解かない)
fs::path node_resolve(const fs::path& base, const fs::path& p) {
	fs::path out = (p.is_absolute() ? p : base / p).lexically_normal();
	if (out.has_relative_path() && !out.has_filename()) out = out.parent_path();
	return out;
}

//.git がファイル (worktree / submodule) なら、その gitdir を指す
fs::path git_dir_of(const fs::path& repo_dir) {
	const fs::path dot_git = repo_dir / ".git";
	if (fs::is_directory(fs::status(dot_git))) return dot_git;
	std::ifstream in(dot_git, std::ios::binary);
	if (!in) throw std::runtime_error("cannot read .git");
	const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	if (in.bad()) throw std::runtime_error("cannot read .git");
	const auto pointer = match_gitdir(code_points(bytes));
	if (!pointer) return dot_git;
	return node_resolve(repo_dir, lapilli::fs::from_utf8(lapilli::text::js_trim(to_utf8(*pointer))));
}

}

std::optional<std::int64_t> last_update_from_reflog(std::string_view text) {
	const std::u32string cps = code_points(text);
	//split(/\r?\n/)
	std::vector<std::u32string_view> lines;
	const std::u32string_view all(cps);
	std::size_t begin = 0;
	for (std::size_t i = 0; i < all.size(); ++i) {
		if (all[i] != '\n') continue;
		const std::size_t end = i > begin && all[i - 1] == '\r' ? i - 1 : i;
		lines.push_back(all.substr(begin, end - begin));
		begin = i + 1;
	}
	lines.push_back(all.substr(begin));
	for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
		const auto match = match_reflog_line(*it);
		if (!match || starts_with(match->second, U"checkout:")) continue;
		const double seconds = lapilli::js_math::js_to_number(to_utf8(match->first));
		const double ms = seconds * 1000;
		if (!std::isfinite(ms) || std::fabs(ms) > kMaxTime) throw std::range_error("Invalid time value");
		return static_cast<std::int64_t>(ms);
	}
	return std::nullopt;
}

std::optional<std::int64_t> read_last_commit_at(const fs::path& repo_dir) {
	try {
		std::ifstream in(git_dir_of(repo_dir) / "logs" / "HEAD", std::ios::binary | std::ios::ate);
		if (!in) return std::nullopt;
		const std::streamoff size = in.tellg();
		if (size < 0) return std::nullopt;
		const std::streamoff length = std::min<std::streamoff>(size, static_cast<std::streamoff>(kReflogTailBytes));
		std::string buffer(static_cast<std::size_t>(length), '\0');
		in.seekg(size - length);
		in.read(buffer.data(), length);
		if (in.gcount() != length) return std::nullopt;
		return last_update_from_reflog(buffer);
	} catch (const std::exception&) {
		return std::nullopt;
	}
}

std::map<std::string, fs::path> list_repo_dirs(const fs::path& root) {
	std::map<std::string, fs::path> dirs;
	std::vector<std::string> names;
	std::error_code ec;
	fs::directory_iterator it(root, ec), end;
	if (ec) return dirs;
	for (; it != end; it.increment(ec)) {
		if (ec) return {};
		//Dirent.isDirectory(): シンボリックリンクはたどらない
		std::error_code sec;
		if (it->symlink_status(sec).type() == fs::file_type::directory) names.push_back(lapilli::fs::to_utf8(it->path().filename()));
	}
	//libuv の scandir と同じく名前のバイト順に読む (小文字で同じ名前なら後のものが勝つ)
	std::sort(names.begin(), names.end());
	for (const std::string& name : names) {
		const fs::path dir = root / lapilli::fs::from_utf8(name);
		std::error_code xec;
		if (fs::exists(dir / ".git", xec)) dirs[pf::text::js_to_lower(lapilli::text::sanitize_utf8(name))] = dir;
	}
	return dirs;
}

std::optional<fs::path> repo_dir_of(const Project& project, const std::map<std::string, fs::path>& dirs) {
	const std::string* keys[] = { &project.name, project.anatomia_repo ? &*project.anatomia_repo : nullptr };
	for (const std::string* key : keys) {
		if (!key || key->empty()) continue;
		const auto found = dirs.find(pf::text::js_to_lower(lapilli::text::js_trim(*key)));
		if (found != dirs.end()) return found->second;
	}
	return std::nullopt;
}

fs::path default_repos_root(const EnvLookup& env, const fs::path& repo_root) {
	const std::string configured = lapilli::text::js_trim(env("PRAEFORMA_GIT_REPOS_ROOT").value_or(""));
	std::error_code ec;
	const fs::path cwd = fs::current_path(ec);
	return configured.empty() ? node_resolve(repo_root, "..") : node_resolve(cwd, lapilli::fs::from_utf8(configured));
}

ProjectGitActivity::ProjectGitActivity(fs::path root, LastCommitReader reader, Clock::duration ttl, std::function<Clock::time_point()> now)
	: root_(std::move(root)), reader_(std::move(reader)), ttl_(ttl), now_(std::move(now)) {}

std::map<std::string, std::optional<std::int64_t>> ProjectGitActivity::lookup(const std::vector<Project>& projects) {
	std::lock_guard lock(mutex_);
	if (!cached_ || now_() - at_ >= ttl_) {
		dirs_ = list_repo_dirs(root_);
		by_dir_.clear();
		for (const auto& [key, dir] : dirs_) by_dir_[dir] = reader_(dir);
		at_ = now_();
		cached_ = true;
	}
	std::map<std::string, std::optional<std::int64_t>> out;
	for (const Project& p : projects) {
		const auto dir = repo_dir_of(p, dirs_);
		out[p.id] = dir ? by_dir_[*dir] : std::nullopt;
	}
	return out;
}

}
