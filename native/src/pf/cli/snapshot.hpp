// Domain: native-server
#pragma once
//設計データの写しの書き出し (server/scripts/pf-snapshot.ts、branch-snapshot/snapshot-manifest.ts の planSnapshotWrite)
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "pf/areas/a10_acceptance_events/snapshot_files.hpp"

namespace pf::cli {

struct SnapshotOptions {
	std::string project;
	std::string url;	//origin だけ
	std::filesystem::path dir;
};
//足りない・形が違えば std::runtime_error
SnapshotOptions parse_snapshot_args(const std::vector<std::string>& args);

//写しの中だけを指す相対パスか
bool is_snapshot_path(std::string_view path);

struct SnapshotPlan {
	std::vector<branch_snapshot::SnapshotFile> write;
	std::vector<std::string> remove;
};
//前回の manifest に載っていて今回生成しないファイルだけを消す (人が置いたファイルは残す)。写しの外を指すものがあれば std::runtime_error
SnapshotPlan plan_snapshot_write(std::vector<branch_snapshot::SnapshotFile> current, const std::string* previous_manifest);

}
