// Domain: declared-frontend
#pragma once
//サービスのリポから、MONAD の画面の宣言と仕様の見出しを読む。git の読み取りのコマンドだけを使い、作業ツリーも ref も変えない
//  正本はサービスのリポ。ここには写しを残さず、commit ごとに読んだ物をメモリに覚えるだけにする
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "lapilli/json.hpp"

namespace pf::frontend {

using lapilli::Json;

struct Ref {
	std::string name;	//"main"、"origin/main"
	std::string commit;
	std::string committed_at;	//ISO 8601
	std::int64_t committed_sec = 0;
	std::string subject;
};

//操作 1 つ。input と output は JSON Schema の形。output は、リポに書いてある時だけある
struct Operation {
	std::string level;
	std::string about;
	Json input = Json::object();
	std::optional<Json> output;
	bool planned = false;	//名前だけが決まっていて、サービスにまだ口が無い
	std::string why;	//planned の訳
	std::string route;	//planned の想定する口
};

//まとめ (app) 1 つと、それが使う宣言
struct Declared {
	std::string app_path;	//リポの中の道
	Json app;
	std::map<std::string, Json> scenes;
	std::map<std::string, Json> parts;
	std::map<std::string, std::string> files;	//"scene cards" → 道
	std::map<std::string, Operation> operations;
	bool has_operations = false;
	std::vector<std::string> problems;	//ファイルの形の誤り

	std::string name() const;
	std::string service() const;
};

struct SpecDocument {
	std::string id = {};
	std::string title = {};
	std::string path = {};
	std::string status = {};
	std::string summary = {};
	std::set<std::string> scenes = {};	//頭書きの scenes
	std::set<std::string> terms = {};	//文中の、操作の名前と "#シーン"
};

//ある commit の中身
struct Snapshot {
	std::string commit;
	std::vector<Declared> declared;
	std::vector<SpecDocument> specs;
};

//--- ファイルの中身から組み立てる (git を使わない) ---
using Files = std::map<std::string, std::string>;
//読む必要のあるファイルか。宣言を 1 つも持たないリポの仕様は読まない
bool is_declaration_file(std::string_view path);
bool is_app_file(std::string_view path);
bool is_spec_file(std::string_view path);
std::vector<Declared> assemble(const Files& files);
SpecDocument read_spec(const std::string& path, std::string_view text);

//--- git ---
//枝 (手元と origin)。新しい順
std::vector<Ref> list_refs(const std::filesystem::path& repo);
//まとめを 1 つでも持つ commit か (ファイルの名前だけを見る)
bool has_declarations(const std::filesystem::path& repo, const std::string& commit);
std::shared_ptr<const Snapshot> read_snapshot(const std::filesystem::path& repo, const std::string& commit);

}
