//server/src/lib/__tests__/project-git-activity.test.ts の移植と、Node で作った reflog の期待値 (tests/fixtures/text.json の reflog)
//題材は架空のプロジェクト。実在の非公開プロジェクト名を書かない
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

#include "pf/utf8_path.hpp"
#include "check.hpp"
#include "lapilli/json.hpp"
#include "pf/db/rows.hpp"
#include "pf/git/activity.hpp"

namespace fs = std::filesystem;
using lapilli::Json;

namespace {

Json fixtures() {
	std::ifstream in(pf::utf8_path(PF_TEST_FIXTURES "/text.json"), std::ios::binary);
	std::stringstream ss;
	ss << in.rdbuf();
	return lapilli::json::parse(ss.str());
}

struct TempDir {
	fs::path path;
	TempDir() {
		std::random_device rd;
		path = fs::temp_directory_path() / ("pf-git-activity-" + std::to_string(rd()) + std::to_string(rd()));
		fs::create_directories(path);
	}
	~TempDir() {
		std::error_code ec;
		fs::remove_all(path, ec);
	}
};

void write_file(const fs::path& p, const std::string& text) {
	std::ofstream out(p, std::ios::binary);
	out << text;
}

std::string iso(std::optional<std::int64_t> ms) { return ms ? pf::db::iso_from_ms(*ms) : std::string("null"); }

std::string line(long long ts, const std::string& msg) {
	return std::string(40, '0') + " " + std::string(40, '1') + " Someone <someone@example.invalid> " + std::to_string(ts) + " +0900\t" + msg;
}

}

TEST_CASE("git リポジトリだけを、大文字小文字を問わない名前で引ける") {
	TempDir root;
	fs::create_directories(root.path / "Garden" / ".git");
	fs::create_directories(root.path / "Tower" / ".git");
	fs::create_directories(root.path / "notes");
	const auto dirs = pf::git::list_repo_dirs(root.path);
	CHECK_EQ(dirs.size(), std::size_t(2));
	CHECK(dirs.count("garden") == 1 && dirs.count("tower") == 1);
	CHECK(pf::git::repo_dir_of({ "1", "garden", std::nullopt }, dirs) == root.path / "Garden");
	CHECK(pf::git::repo_dir_of({ "2", "光の塔", "tower" }, dirs) == root.path / "Tower");
	CHECK(!pf::git::repo_dir_of({ "3", "notes", std::nullopt }, dirs));
	CHECK(!pf::git::repo_dir_of({ "4", "../Garden", std::nullopt }, dirs));
	CHECK(pf::git::repo_dir_of({ "5", " GARDEN ", std::nullopt }, dirs) == root.path / "Garden");
}

TEST_CASE("UTF-8 のプロジェクト名で日本語と空白を含むパスを引ける") {
	TempDir root;
	const auto repo = root.path / u8"光の塔 A";
	fs::create_directories(repo / ".git");
	const auto dirs = pf::git::list_repo_dirs(root.path);
	CHECK(pf::git::repo_dir_of({ "1", "光の塔 a", std::nullopt }, dirs) == repo);
}

TEST_CASE("置き場所が無ければ空") {
	CHECK(pf::git::list_repo_dirs(fs::temp_directory_path() / "pf-git-activity-missing-root").empty());
}

TEST_CASE("最新コミット時刻は TTL の間は読み直さない") {
	TempDir root;
	fs::create_directories(root.path / "Garden" / ".git");
	fs::create_directories(root.path / "Tower" / ".git");
	using Clock = pf::git::ProjectGitActivity::Clock;
	Clock::time_point now{};
	int reads = 0;
	pf::git::ProjectGitActivity activity(root.path, [&](const fs::path& dir) -> std::optional<std::int64_t> {
		++reads;
		if (dir.filename() == "Garden") return 1790000000000;
		return std::nullopt;
	}, std::chrono::milliseconds(1000), [&] { return now; });
	const std::vector<pf::git::Project> projects{ { "g", "Garden", std::nullopt }, { "t", "Tower", std::nullopt }, { "x", "Nowhere", std::nullopt } };
	const auto a = activity.lookup(projects);
	CHECK_EQ(iso(a.at("g")), std::string("2026-09-21T14:13:20.000Z"));
	CHECK(!a.at("t") && !a.at("x"));
	CHECK_EQ(reads, 2);
	now += std::chrono::milliseconds(999);
	activity.lookup(projects);
	CHECK_EQ(reads, 2);
	now += std::chrono::milliseconds(1);
	activity.lookup(projects);
	CHECK_EQ(reads, 4);
}

TEST_CASE("reflog: Node の lastUpdateFromReflog と同じ") {
	const Json f = fixtures();
	for (const Json& c : f.at("reflog")) {
		const std::string input = c.at(0).get<std::string>();
		std::string got;
		try {
			got = iso(pf::git::last_update_from_reflog(input));
		} catch (const std::range_error&) {
			got = "throws";
		}
		CHECK_EQ(got, c.at(1).is_null() ? std::string("null") : c.at(1).get<std::string>());
	}
}

TEST_CASE("git を起動せず reflog を読み、worktree の .git ファイルもたどる") {
	TempDir root;
	fs::create_directories(root.path / "Garden" / ".git" / "logs");
	write_file(root.path / "Garden" / ".git" / "logs" / "HEAD", line(1790000000, "commit (initial): 庭") + "\n");
	fs::create_directories(root.path / "Garden" / ".git" / "worktrees" / "wt" / "logs");
	write_file(root.path / "Garden" / ".git" / "worktrees" / "wt" / "logs" / "HEAD", line(1790000500, "commit: 温室") + "\n");
	fs::create_directories(root.path / "Garden-wt");
	write_file(root.path / "Garden-wt" / ".git", "gitdir: " + pf::path_utf8(root.path / "Garden" / ".git" / "worktrees" / "wt") + "\n");
	//相対の gitdir と、前に別の行があるもの
	fs::create_directories(root.path / "Garden-rel");
	write_file(root.path / "Garden-rel" / ".git", "# note\r\ngitdir:   ../Garden/.git/worktrees/wt  \r\n");
	fs::create_directories(root.path / "Empty" / ".git");
	//64 KiB より長い reflog は末尾だけ読む
	fs::create_directories(root.path / "Long" / ".git" / "logs");
	std::string long_log;
	while (long_log.size() < 200 * 1024) long_log += line(1700000000, "commit: old") + "\n";
	long_log += line(1790000900, "commit: new") + "\n";
	write_file(root.path / "Long" / ".git" / "logs" / "HEAD", long_log);
	CHECK_EQ(iso(pf::git::read_last_commit_at(root.path / "Garden")), pf::db::iso_from_ms(1790000000000));
	CHECK_EQ(iso(pf::git::read_last_commit_at(root.path / "Garden-wt")), pf::db::iso_from_ms(1790000500000));
	CHECK_EQ(iso(pf::git::read_last_commit_at(root.path / "Garden-rel")), pf::db::iso_from_ms(1790000500000));
	CHECK_EQ(iso(pf::git::read_last_commit_at(root.path / "Empty")), std::string("null"));
	CHECK_EQ(iso(pf::git::read_last_commit_at(root.path / "Long")), pf::db::iso_from_ms(1790000900000));
	CHECK_EQ(iso(pf::git::read_last_commit_at(root.path / "Missing")), std::string("null"));
}

PF_TEST_MAIN()
