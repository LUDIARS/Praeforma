// Domain: declared-frontend
#pragma once
//Pf の画面から使う操作の表。名前・段・入力と答えの形・実体を 1 か所に持つ。ui/interface/praeforma.operations.json はこの表から作る
//  書く操作が残す印や状態の判断 (食い違い、見直し、足りない物) も、画面ではなくここが出す
//Thread-safety: 表は作った後に変えない。実体は要求ごとに DB の接続を借りる
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/http/app.hpp"

namespace pf::frontend {

using lapilli::Json;

inline constexpr const char* kService = "praeforma";
inline constexpr const char* kContract = "praeforma-front/1";

enum class Level { read, write, human };
std::string_view level_name(Level level);

//1 回の呼び出し。DB は使う時に借りる (シーンの操作は DB を使わない)
class Call {
public:
	Call(const http::AppContext& app, const Json& input) : app(app), input(input) {}
	const http::AppContext& app;
	const Json& input;

	db::Connection& db();
	std::string text(const char* name) const;	//無ければ空
	//input.project か、無ければ最後に動いたプロジェクト。見てよい人か (edit なら書いてよい人か) も確かめる
	std::string project(bool edit = false);
	bool can_edit();	//project() の後に使う

private:
	std::optional<db::Pool::Lease> lease_;
	std::string role_;
};

struct ScreenOperation {
	std::string name;
	Level level = Level::read;
	std::string about;
	Json input;	//短い書き方 (shapes.hpp)
	Json output;
	std::function<Json(Call&)> run;
	Json input_schema;	//input を広げた物
	Json output_schema;
};

const std::vector<ScreenOperation>& screen_operations();
const ScreenOperation* find_operation(std::string_view name);
//FORMAT_SCREEN.md §6 の形の一覧
Json operations_document();

//--- 範囲ごとの操作 (operations.cpp が並べる) ---
std::vector<ScreenOperation> ux_operations();
std::vector<ScreenOperation> spec_operations();
std::vector<ScreenOperation> scene_operations();
std::vector<ScreenOperation> talk_operations();
std::vector<ScreenOperation> revision_operations();

//--- 範囲で共有する物 ---
//1 列目に JSON を返す問い合わせの全部の行 / 最初の行
Json json_rows(db::Statement& stmt);
std::optional<Json> json_row(db::Statement& stmt);
//{ id, name }
Json project_head(db::Connection& db, const std::string& project);
//仕様と原則の関係を数える時の、印の決め方 (SQL の式)。f = spec_principle_follows、p = spec_principles、s = specs
inline constexpr const char* kStaleSql = "(f.spec_version <> s.version OR f.principle_revision <> p.revision OR p.state <> 'adopted')";
//時刻を ISO 8601 の文字にする SQL
std::string iso_sql(const std::string& column);

}
