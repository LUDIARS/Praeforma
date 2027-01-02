// Domain: declared-frontend
#pragma once
//宣言 1 組から、シーンごとの IN/OUT と足りない物を割り出す。置いたパーツの中までたどり、どの操作に何を渡し、答えのどの欄を見せるかを集める
//  見る物は「つながり」だけ。書式の細かい検査は、描く側 (ui/web/declaration.js) が描く前にもう一度行う
//Thread-safety: 状態を持たない
#include <map>
#include <set>
#include <string>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/areas/a13_frontend/repo_reader.hpp"

namespace pf::frontend {

//シーンが使う操作 1 つ
struct OperationUse {
	std::string op;
	std::map<std::string, std::set<std::string>> given;	//入力の名前 → 渡す物 ("{$state.id}"、"入力欄「名前」")
	std::set<std::string> fields;	//見せる答えの欄 ("teams[].name")
	std::set<std::string> parts;
	bool confirms = false;
};

struct SceneLink {
	std::string to;	//シーンの名前か、サービスの画面の道
	bool scene = false;
	bool exists = true;
};

struct SceneReport {
	std::string name;
	std::string title;
	std::map<std::string, std::string> parts;	//置いたパーツ (差し替えた後の名前) → 差し替える前の名前
	std::vector<OperationUse> reads;
	std::vector<OperationUse> acts;
	std::vector<SceneLink> links;
	std::vector<Json> missing;	//欠けた必須パーツ { part, why }
	std::vector<std::string> problems;

	//使う操作のうち、口がまだ無い物の割合。all: 全部動く、some: 一部、none: 動かない、still: 操作を使わない
	std::string works(const Declared& set) const;
};

SceneReport inspect_scene(const Declared& set, const std::string& scene);

//シーンに関わる仕様。how は "named" (仕様の頭書きにシーンの名前がある) か "mentioned" (文中に操作かシーンの名前が出る)
struct SpecLink {
	const SpecDocument* spec = nullptr;
	std::string how = {};
	std::vector<std::string> terms = {};
};
std::vector<SpecLink> specs_of(const Snapshot& snapshot, const SceneReport& scene);

//このシーンだけを描くのに要る物 { declarations, operations, shapes }。移り先のシーンは中身を空にする
Json drawing_of(const Declared& set, const SceneReport& scene);

}
