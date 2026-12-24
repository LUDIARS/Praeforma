// Domain: acceptance-tracking
#pragma once
//各ブランチの .praeforma/ に置く写しの中身と比較 (server/src/lib/branch-snapshot/ の snapshot-manifest・stable-json・snapshot-files・compare)。
//DB も git も読まない
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lapilli/json.hpp"

namespace pf::branch_snapshot {

inline constexpr const char* snapshot_dir = ".praeforma";
inline constexpr const char* snapshot_manifest = ".praeforma/manifest.json";

struct SnapshotFile {
	std::string path;
	std::string content;
};

//stableJson: キーを UTF-16 の順に並べ、利用者を特定する項目 (…By・…UserId・…DisplayName) を捨て、字下げ 2 で末尾に改行
std::string stable_json(const lapilli::Json& value);

//buildSnapshotFiles: manifest が先頭。model は load_export_model の形
std::vector<SnapshotFile> build_snapshot_files(const lapilli::Json& model, const std::string& spec_version);

struct Manifest {
	std::string spec_version;
	std::vector<std::string> files;
};
//parseSnapshotManifest。読めない・形が違えば空
std::optional<Manifest> parse_manifest(const std::string* text);

//compareSnapshot: { state, branchSpecVersion, files }。branch は写しのディレクトリの中身 (無ければ空)
lapilli::Json compare_snapshot(const std::vector<SnapshotFile>& current, const std::map<std::string, std::string>& branch);

}
