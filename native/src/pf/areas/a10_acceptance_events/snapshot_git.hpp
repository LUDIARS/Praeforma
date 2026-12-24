// Domain: acceptance-tracking
#pragma once
//ブランチの写しを git から読む (server/src/lib/branch-snapshot/snapshot-git.ts)。読み取りのコマンドだけで、作業ツリーも ref も変えない
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace pf::branch_snapshot {

struct BranchHead {
	std::string name;
	std::string commit;
	std::string updated_at;
};

//for-each-ref の出力を読む (parseBranchList)
std::vector<BranchHead> parse_branch_list(std::string_view out);

//ローカルブランチを新しい順に最大 50 件。git が失敗したら 500 git_failed:for-each-ref
std::vector<BranchHead> list_branches(const std::filesystem::path& repo_dir);

//コミットの写しのディレクトリの中身 (最大 64 件。読めなかったファイルは入れない)。一覧が取れなければ 500 git_failed:ls-tree
std::map<std::string, std::string> read_snapshot_at(const std::filesystem::path& repo_dir, const std::string& commit);

}
