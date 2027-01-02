// Domain: declared-frontend
//宣言の読み取りと、シーンの検査。DB も git も使わない。見本のサービスは作り物
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "check.hpp"
#include "pf/areas/a13_frontend/operations.hpp"
#include "pf/areas/a13_frontend/repo_reader.hpp"
#include "pf/areas/a13_frontend/scene_report.hpp"
#include "pf/areas/a13_frontend/shapes.hpp"
#include "pf/areas/a13_frontend/site.hpp"

using namespace pf::frontend;
namespace fs = std::filesystem;

namespace {

const fs::path kUi = fs::path(PF_TEST_FIXTURES) / ".." / ".." / ".." / "ui";

const char* kApp = R"({"format":"ludiars-ui/1","kind":"app","name":"shop","service":"shop","contract":"shop-front/1","title":"店","scenes":["list"],"swap":{"note":"my-note"},"words":{"errors":{"gone":"ない"},"kind":{"a":"あ"}}})";
const char* kList = R"({"format":"ludiars-ui/1","kind":"scene","name":"list","title":"一覧","needs":[{"part":"rows","why":"並びを見る"}],"state":{"q":""},
  "body":[{"type":"part","part":"note"},{"type":"part","part":"rows","with":{"q":"{$state.q}"},"on":{"open":{"go":"item","with":{"id":"{$event.id}"}}}}]})";
const char* kItem = R"({"format":"ludiars-ui/1","kind":"scene","name":"item","title":"1 件","state":{"id":""},"body":[{"type":"part","part":"one","with":{"id":"{$state.id}"}}]})";
const char* kRows = R"({"format":"ludiars-ui/1","kind":"part","name":"rows","title":"並び","props":{"q":{"type":"text","default":""}},"emits":{"open":["id"]},"reads":{"page":{"op":"items.list","input":{"q":"{$props.q}"}}},"words":{"kind":{"a":"A"}},
  "body":[{"type":"list","from":"$reads.page.items","key":"id","title":"{name}","badges":[{"value":"{kind|words:kind}"}],"body":[{"type":"text","value":"{tags.0}"},{"type":"link","label":"開く","emit":{"event":"open","with":{"id":"{id}"}}}]}]})";
const char* kOne = R"({"format":"ludiars-ui/1","kind":"part","name":"one","title":"中身","props":{"id":{"type":"text"}},"reads":{"page":{"op":"items.get","input":{"id":"{$props.id}"}}},
  "body":[{"type":"text","value":"{$reads.page.name??$reads.page.id}"},{"type":"form","fields":[{"name":"name","label":"名前","input":"text"}],"submit":{"label":"直す","op":"items.save","input":{"id":"{$props.id}"},"confirm":"直す"}}]})";
const char* kNote = R"({"format":"ludiars-ui/1","kind":"part","name":"my-note","title":"メモ","body":[{"type":"text","value":"メモ"}]})";
const char* kOperations = R"({"format":"ludiars-ui/1","kind":"operations","name":"shop","contract":"shop-front/1","operations":{
  "items.list":{"level":"read","about":"並び","input":{"type":"object","additionalProperties":false,"properties":{"q":{"type":"string"}}}},
  "items.get":{"level":"read","about":"1 件","input":{"type":"object","additionalProperties":false,"properties":{"id":{"type":"string"}},"required":["id"]}}}})";
const char* kAnswers = R"({"items.list":{"output":{"items":[{"id":"text","name":"text","kind":"=a|b","tags":["text"]}]}},"items.get":{"output":{"id":"text","name":"text?"}}})";
const char* kPlanned = R"({"items.save":{"level":"write","about":"直す","input":{"id":"text:40","name?":"text"},"output":{"id":"text"},"why":"まだ書けない","route":"PUT /items"}})";

Files shop() {
	return { { "ui/screens/shop.app.json", kApp }, { "ui/screens/list.scene.json", kList }, { "ui/screens/item.scene.json", kItem }, { "ui/screens/rows.part.json", kRows }, { "ui/screens/one.part.json", kOne },
		{ "ui/screens/my-note.part.json", kNote }, { "ui/interface/shop.operations.json", kOperations }, { "ui/interface/answers/items.json", kAnswers }, { "ui/interface/planned/items.json", kPlanned } };
}

Declared one(const Files& files) {
	auto made = assemble(files);
	CHECK_EQ(made.size(), std::size_t{ 1 });
	return made.empty() ? Declared() : std::move(made.front());
}

//text の中の from を to にした 1 組
SceneReport broken(const std::string& path, const std::string& from, const std::string& to, const std::string& scene) {
	Files files = shop();
	std::string& text = files.at(path);
	const std::size_t at = text.find(from);
	CHECK(at != std::string::npos);
	text.replace(at, from.size(), to);
	return inspect_scene(one(files), scene);
}

bool says(const SceneReport& report, const std::string& word) {
	return std::ranges::any_of(report.problems, [&](const std::string& line) { return line.contains(word); });
}

std::string read_file(const fs::path& path) {
	std::ifstream in(path, std::ios::binary);
	std::ostringstream out;
	out << in.rdbuf();
	return out.str();
}

}

TEST_CASE("形: 短い書き方を広げ、値を照らし、欄の道をたどる") {
	const Json shape = expand_shape(Json::parse(R"({"teams":[{"name":"text:5","state":"=a|b?","at?":"iso"}],"more":{"*":"integer"}})"));
	CHECK(!mismatch(shape, Json::parse(R"({"teams":[{"name":"abc","state":null}],"more":{"x":1}})")));
	CHECK(mismatch(shape, Json::parse(R"({"teams":[{"name":"abcdef","state":"a"}],"more":{}})")).has_value());
	CHECK(mismatch(shape, Json::parse(R"({"teams":[{"name":"a","state":"c"}],"more":{}})")).has_value());
	CHECK(mismatch(shape, Json::parse(R"({"teams":[]})")).has_value());
	CHECK(shape_at(shape, "teams[].name") != nullptr);
	CHECK(shape_at(shape, "teams[].nothing") == nullptr);
	CHECK(shape_at(shape, "more.anything") != nullptr);
	const Json week = expand_shape(Json::parse(R"({"days":{"0?":[{"title":"text"}],"1?":[{"title":"text"}]},"one":{"name":"text"}})"));
	CHECK(shape_at(week, "days[][].title") != nullptr);
	CHECK(shape_at(week, "days[][].nothing") == nullptr);
	CHECK(shape_at(week, "one[].name") == nullptr);
	CHECK(shape_at(shape, "more[]") != nullptr);
	CHECK_THROWS(expand_shape(Json("word")));
	const Json input = expand_input(Json{ { "id", "text" } });
	CHECK(mismatch(input, Json{ { "id", "a" }, { "extra", 1 } }).has_value());
	CHECK(mismatch(input, Json::object()).has_value());
}

TEST_CASE("宣言: 分けて置いた宣言・操作・答えの形を 1 組にする") {
	const Declared set = one(shop());
	CHECK_EQ(set.problems.size(), std::size_t{ 0 });
	CHECK_EQ(set.scenes.size(), std::size_t{ 2 });
	CHECK_EQ(set.parts.size(), std::size_t{ 3 });
	CHECK(set.operations.at("items.save").planned);
	CHECK_EQ(set.operations.at("items.save").route, std::string("PUT /items"));
	CHECK(set.operations.at("items.list").output.has_value());
	CHECK(!set.operations.at("items.list").planned);
	//1 つのフォルダに平らに置いた物も同じに読む
	Files flat;
	for (const auto& [path, text] : shop()) if (!path.contains("answers") && !path.contains("planned")) flat["web/ui/" + path.substr(path.rfind('/') + 1)] = text;
	CHECK_EQ(one(flat).operations.size(), std::size_t{ 2 });
	//見本と試験の宣言、宣言でない app.json は数えない
	CHECK(!is_app_file("examples/screen/shop.app.json"));
	CHECK(!is_app_file("ui/tests/shop.app.json"));
	CHECK_EQ(assemble({ { "web/tsconfig.app.json", "{ /* 設定 */ }" } }).size(), std::size_t{ 0 });
}

TEST_CASE("シーン: 渡す物、見せる欄、行き先、差し替えを集める") {
	const Declared set = one(shop());
	const SceneReport list = inspect_scene(set, "list");
	CHECK_EQ(list.problems.size(), std::size_t{ 0 });
	CHECK_EQ(list.missing.size(), std::size_t{ 0 });
	CHECK_EQ(list.parts.at("my-note"), std::string("note"));
	CHECK_EQ(list.reads.size(), std::size_t{ 1 });
	CHECK(list.reads.front().given.at("q").contains("{$props.q}"));
	CHECK((list.reads.front().fields == std::set<std::string>{ "items", "items[].id", "items[].kind", "items[].name", "items[].tags" }));
	CHECK_EQ(list.links.size(), std::size_t{ 1 });
	CHECK_EQ(list.links.front().to, std::string("item"));
	CHECK_EQ(list.works(set), std::string("all"));
	const SceneReport item = inspect_scene(set, "item");
	CHECK_EQ(item.problems.size(), std::size_t{ 0 });
	CHECK_EQ(item.works(set), std::string("some"));
	CHECK(item.acts.front().confirms);
	CHECK(item.acts.front().given.at("name").contains("入力欄「名前」"));
}

TEST_CASE("シーン: 欠けと食い違いを見つける") {
	CHECK_EQ(broken("ui/screens/list.scene.json", "\"needs\":[{\"part\":\"rows\"", "\"needs\":[{\"part\":\"search\"", "list").missing.size(), std::size_t{ 1 });
	CHECK(says(broken("ui/screens/list.scene.json", "\"part\":\"rows\",\"with\"", "\"part\":\"gone\",\"with\"", "list"), "無いパーツ gone"));
	CHECK(says(broken("ui/screens/list.scene.json", "\"go\":\"item\"", "\"go\":\"gone\"", "list"), "無いシーン gone"));
	CHECK(says(broken("ui/screens/list.scene.json", "\"with\":{\"id\"", "\"with\":{\"key\"", "list"), "受けない値 key"));
	CHECK(says(broken("ui/screens/rows.part.json", "items.list", "items.find", "list"), "無い操作 items.find"));
	CHECK(says(broken("ui/screens/rows.part.json", "\"input\":{\"q\"", "\"input\":{\"word\"", "list"), "入力に無い word"));
	CHECK(says(broken("ui/screens/rows.part.json", "{name}", "{title}", "list"), "答えに無い欄 items[].title"));
	CHECK(says(broken("ui/screens/one.part.json", ",\"input\":{\"id\":\"{$props.id}\"}}}", "}}", "item"), "items.get の入力 id を渡していない"));
	CHECK(says(broken("ui/screens/one.part.json", "\"op\":\"items.save\"", "\"op\":\"items.list\"", "item"), "読む操作"));
	//自分の中に自分を置いても止まる
	CHECK(says(broken("ui/screens/my-note.part.json", "{\"type\":\"text\",\"value\":\"メモ\"}", "{\"type\":\"part\",\"part\":\"my-note\"}", "list"), "自分の中"));
}

TEST_CASE("描くのに要る物だけを渡し、移り先は中身を空にする") {
	const Declared set = one(shop());
	const Json drawing = drawing_of(set, inspect_scene(set, "list"));
	CHECK_EQ(drawing["declarations"].size(), std::size_t{ 5 });	//まとめ、パーツ 2、シーン、移り先
	CHECK_EQ(drawing["declarations"][0]["scenes"], Json::array({ "list" }));
	CHECK_EQ(drawing["declarations"].back()["body"], Json::array());
	CHECK(drawing["operations"]["operations"].contains("items.list"));
	CHECK(!drawing["operations"]["operations"].contains("items.get"));
	CHECK(drawing["shapes"].contains("items.list"));
}

TEST_CASE("仕様: 名指しと、文中の操作の名前でつなぐ") {
	const SpecDocument named = read_spec("spec/a.md", "---\nid: A-1\ntitle: 一覧の仕様\nscenes: [list]\n---\n# 見出し\n\n並びを見せる。`/ui#item` も使う。\n");
	CHECK_EQ(named.title, std::string("一覧の仕様"));
	CHECK_EQ(named.summary, std::string("並びを見せる。`/ui#item` も使う。"));
	CHECK(named.scenes.contains("list"));
	CHECK(named.terms.contains("#item"));
	const SpecDocument mentioned = read_spec("spec/b.md", "# 並び\n\n`items.list` で読む。\n```\nitems.get\n```\n");
	Snapshot snapshot;
	snapshot.declared = assemble(shop());
	snapshot.specs = { mentioned, named, read_spec("spec/c.md", "# 関わりなし\n") };
	const auto links = specs_of(snapshot, inspect_scene(snapshot.declared.front(), "list"));
	CHECK_EQ(links.size(), std::size_t{ 2 });
	CHECK_EQ(links[0].how, std::string("named"));
	CHECK_EQ(links[1].how, std::string("mentioned"));
}

TEST_CASE("Pf 自身の画面: 操作の一覧は表のまま、宣言に欠けが無い") {
	const fs::path listed = kUi / "interface" / "praeforma.operations.json";
	const std::string made = lapilli::json::stringify(operations_document());
	//操作の表を変えた時は、この環境変数を付けて動かすと書き直す
	if (std::getenv("PF_WRITE_OPERATIONS")) std::ofstream(listed, std::ios::binary) << operations_document().dump(1) << "\n";
	CHECK_EQ(lapilli::json::stringify(Json::parse(read_file(listed))), made);

	Files files;
	for (const auto& entry : fs::directory_iterator(kUi / "screens")) files["ui/screens/" + entry.path().filename().string()] = read_file(entry.path());
	files["ui/interface/praeforma.operations.json"] = read_file(listed);
	const Declared set = one(files);
	for (const std::string& line : set.problems) CHECK_EQ(line, std::string());
	for (const auto& [name, scene] : set.scenes) {
		const SceneReport report = inspect_scene(set, name);
		for (const std::string& line : report.problems) CHECK_EQ(line, std::string());
		CHECK_EQ(report.missing.size(), std::size_t{ 0 });
	}
	CHECK_EQ(declarations(kUi).size(), set.scenes.size() + set.parts.size() + 1);
}

TEST_CASE("配信: 決めたファイルだけを、外から読ませない CSP で配る") {
	const auto header = [](const portus::Reply& reply, const std::string& name) {
		const auto it = std::ranges::find(reply.headers, name, [](const auto& one) { return one.first; });
		return it == reply.headers.end() ? std::string() : it->second;
	};
	const auto page = serve_ui(kUi, "");
	CHECK_EQ(page.status, 200);
	CHECK(header(page, "Content-Security-Policy").contains("script-src 'self'"));
	CHECK(header(page, "Content-Security-Policy").contains("frame-ancestors 'none'"));
	CHECK(!header(serve_ui(kUi, "preview.html"), "Content-Security-Policy").contains("connect-src"));
	for (const char* name : { "check.mjs", "../screens/ux.scene.json", "README.md", "..", "interface" }) CHECK_EQ(serve_ui(kUi, name).status, 404);
}

PF_TEST_MAIN()
