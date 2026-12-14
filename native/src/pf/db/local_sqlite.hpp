#pragma once
//個人用 SQLite の状態。段0では DB を作らない (表の作成と ALTER は Node 版 initLocalDb が受け持つ)
#include <optional>
#include <string>

namespace pf {

struct DbState {
	bool ok = false;
	std::optional<std::string> error;	//ok でないときの理由。秘密値・接続文字列は入れない
};

//既存の DB ファイルを開けるか確かめる。開いた接続はすぐ閉じる
DbState probe_local_sqlite(const std::string& path);

}
