// Domain: spec-authoring
//体系の組み立ての段のうち、DB と LLM の要らない部分。結果の形は spec/interface/spec-structure.md
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

#include "check.hpp"
#include "test_db.hpp"
#include "lapilli/json.hpp"
#include "pf/areas/a11_structure/stages.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/fragment_core.hpp"
#include "pf/routes/generation.hpp"
#include "pf/routes/scene_map.hpp"

using lapilli::Json;
namespace structure = pf::structure;

namespace {

Json change(const Json& spec, int fragments) {
	Json ids = Json::array();
	for (int i = 0; i < fragments; ++i) ids.push_back("f" + std::to_string(i));
	return Json{ { "specId", spec }, { "domainId", "d1" }, { "title", "題" }, { "fragmentIds", ids } };
}

Json scene(const std::string& id, const Json& specs, const Json& outgoing) {
	return Json{ { "id", id }, { "name", id }, { "kind", "screen" }, { "isDefault", id == "a" }, { "specs", specs }, { "outgoing", outgoing },
		{ "anatomiaSceneId", id == "b" ? Json("code-b") : Json("") }, { "hasCapture", false } };
}

std::string refused(void (*check)(const Json&), const Json& material) {
	try {
		check(material);
		return "";
	} catch (const pf::http::AppError& e) {
		return e.error();
	}
}

}

TEST_CASE("structure: 断片とドメインが無い資料を断る") {
	const Json empty{ { "fragments", Json::array() }, { "domains", Json::array() } };
	const Json full{ { "fragments", { 1 } }, { "domains", { 1 } } };
	CHECK_EQ(refused(structure::require_fragments, empty), "no_pending_fragments");
	CHECK_EQ(refused(structure::require_domains, empty), "domain_required");
	CHECK_EQ(refused(structure::require_fragments, full), "");
	CHECK_EQ(refused(structure::require_domains, full), "");
}

TEST_CASE("structure: 断片の抜き書きは 100 字まで") {
	std::string content;
	for (int i = 0; i < 120; ++i) content += "あ";
	const Json out = structure::fragments_result(Json{ { "fragments", { Json{ { "id", "f1" }, { "revision", 3 }, { "content", content } } } } });
	CHECK_EQ(out.at("total").get<int>(), 1);
	CHECK_EQ(out.at("items")[0].at("excerpt").get<std::string>().size(), std::size_t{ 300 });
	CHECK_EQ(out.at("items")[0].at("revision").get<int>(), 3);
}

TEST_CASE("structure: 案の結果は変更の要点だけ") {
	Json plan{ { "changes", { change("s1", 2), change(nullptr, 1) } }, { "deferred", { 1 } } };
	Json out = structure::structure_result(Json{ { "id", "p1" }, { "plan", plan } });
	CHECK_EQ(lapilli::json::stringify(out),
		R"({"proposal":"p1","changes":[{"index":0,"spec":"s1","domain":"d1","title":"題","fragments":2},{"index":1,"spec":null,"domain":"d1","title":"題","fragments":1}],"deferred":1,"rejected":0})");
	for (int i = 0; i < 120; ++i) plan["changes"].push_back(change(nullptr, 1));
	out = structure::structure_result(Json{ { "id", "p1" }, { "plan", plan } });
	CHECK_EQ(out.at("changes").size(), std::size_t{ 100 });
}

TEST_CASE("structure: 地図は触れる変更と、置き場の無い変更を分ける") {
	const Json spec1{ { "id", "s1" } }, spec2{ { "id", "s2" } };
	const Json to_b{ { "toLayoutId", "b" } }, to_a{ { "toLayoutId", "a" } };
	const Json map{ { "scenes", { scene("a", Json::array({ spec1, spec2 }), Json::array({ to_b, to_a, to_b })), scene("b", Json::array({ spec2 }), Json::array()) } } };
	const Json plan{ { "changes", { change(nullptr, 1), change("s2", 1), change("s1", 1) } } };
	const Json out = structure::scene_graph_result(map, plan);
	CHECK_EQ(lapilli::json::stringify(out.at("scenes")[0].at("touchedBy")), "[1,2]");
	CHECK_EQ(lapilli::json::stringify(out.at("scenes")[1].at("touchedBy")), "[1]");
	CHECK(out.at("scenes")[0].at("codeScene").is_null());
	CHECK_EQ(out.at("scenes")[1].at("codeScene").get<std::string>(), "code-b");
	CHECK_EQ(lapilli::json::stringify(out.at("edges")), R"([{"from":"a","to":"b","count":2},{"from":"a","to":"a","count":1}])");
	CHECK_EQ(lapilli::json::stringify(out.at("unplaced")), "[0]");
}

//仕様 2 件 (s1 はシーン直付け、s2 は配置した物を通す)、シーン 2 つ、断片 1 件の project
DB_TEST_CASE("structure: 五つの段が DB から結果を作る") {
	db.exec("INSERT INTO projects(id,name,org_id,owner_user_id) VALUES('p','試し','o','u')");
	const auto refusal = [&](auto&& run) {
		try {
			run();
			return std::string();
		} catch (const pf::http::AppError& e) {
			return e.error();
		}
	};
	CHECK_EQ(refusal([&] { structure::spec_check(db, "p"); }), "domain_required");
	db.exec("INSERT INTO domains(id,project_id,name) VALUES('d1','p','核')");
	CHECK_EQ(refusal([&] { structure::load_material(db, "p", ""); }), "no_pending_fragments");

	db.exec("INSERT INTO specs(id,project_id,code,title,created_by) VALUES('s1','p','A-1','直付け','u'),('s2','p','A-2','物を通す','u')");
	db.exec("INSERT INTO objects(id,project_id,domain_id,label) VALUES('o1','p','d1','扉')");
	db.exec("INSERT INTO layouts(id,project_id,name,description,kind,is_default) VALUES('l1','p','入口','最初','screen',true),('l2','p','奥',NULL,'screen',false)");
	db.exec("INSERT INTO layout_objects(id,layout_id,object_id) VALUES('lo1','l1','o1')");
	db.exec("INSERT INTO spec_targets(spec_id,kind,ref_id) VALUES('s1','layout','l1'),('s2','object','o1')");
	db.exec("INSERT INTO transitions(id,project_id,from_layout_id,to_layout_id,trigger) VALUES('t1','p','l1','l2','tap'),('t2','p','l1','l2','hold')");
	db.exec("INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by) VALUES('f1','p','扉を開ける','pf','e1','u')");

	//仕様とドメインを足すたびに、DB が版を一つ進める
	CHECK_EQ(lapilli::json::stringify(structure::spec_check(db, "p")), R"({"head":{"major":0,"minor":0,"patch":3,"revision":3},"specs":2,"domains":1})");
	const Json material = structure::load_material(db, "p", "");
	CHECK_EQ(lapilli::json::stringify(structure::fragments_result(material)), R"({"total":1,"items":[{"id":"f1","revision":1,"excerpt":"扉を開ける"}]})");
	CHECK_EQ(refusal([&] { structure::load_material(db, "p", "no-such-sprint"); }), "no_pending_fragments");

	const Json plan{ { "changes", { change("s2", 1), change(nullptr, 1) } }, { "deferred", Json::array() } };
	const Json proposal = pf::routes::save_reconstruction(db, "p", material, plan);
	CHECK(proposal.at("confirmedVersion").is_null());
	CHECK_EQ(structure::structure_result(proposal).at("changes").size(), std::size_t{ 2 });

	const Json map = pf::routes::load_scene_map(db, "p");
	const Json graph = structure::scene_graph_result(map, plan);
	CHECK_EQ(lapilli::json::stringify(graph),
		R"({"scenes":[{"id":"l1","name":"入口","kind":"screen","isDefault":true,"specs":2,"touchedBy":[0],"codeScene":null,"hasCapture":false},)"
		R"({"id":"l2","name":"奥","kind":"screen","isDefault":false,"specs":0,"touchedBy":[],"codeScene":null,"hasCapture":false}],)"
		R"("edges":[{"from":"l1","to":"l2","count":2}],"unplaced":[1]})");

	CHECK_EQ(lapilli::json::stringify(structure::scene_detail(db, "p", "l1", map, plan)),
		R"({"name":"入口","kind":"screen","description":"最初","specs":[{"id":"s1","code":"A-1","title":"直付け","via":"scene"},{"id":"s2","code":"A-2","title":"物を通す","via":"actor"}],)"
		R"("changes":[0],"parts":[{"id":"o1","label":"扉","shape":"cube","spec":"A-2 物を通す"}],)"
		R"("outgoing":[{"to":"l2","trigger":"tap","label":""},{"to":"l2","trigger":"hold","label":""}],"incoming":0,"editor":{"revision":0,"frames":1,"elements":1,"hasCapture":false}})");
	db.exec(R"SQL(INSERT INTO scene_documents(layout_id,project_id,payload,revision,updated_at)
		VALUES('l2','p','{"sources":[],"canvas":{"frames":[{},{}],"elements":[{},{},{}]}}',7,now()))SQL");
	CHECK_EQ(lapilli::json::stringify(structure::scene_detail(db, "p", "l2", map, plan).at("editor")), R"({"revision":7,"frames":2,"elements":3,"hasCapture":false})");
	db.exec("UPDATE layouts SET deleted_at=now() WHERE id='l2'");
	CHECK_EQ(refusal([&] { structure::scene_detail(db, "p", "l2", map, plan); }), "scene_not_found");
	CHECK_EQ(refusal([&] { structure::scene_detail(db, "p", "no-such-scene", map, plan); }), "scene_not_found");

	//案は未確定のまま。仕様と断片は変わらない
	auto stmt = db.prepare("SELECT (SELECT SUM(version) FROM specs),(SELECT COUNT(*) FROM spec_reconstruction_fragments),(SELECT COUNT(*) FROM spec_reconstructions WHERE confirmed_version IS NULL)");
	CHECK_EQ(stmt.first([](const pf::db::Row& row) { return std::string(row.text(0)) + "/" + std::string(row.text(1)) + "/" + std::string(row.text(2)); }).value_or(""), "2/0/1");
}

#ifndef _WIN32
TEST_CASE("structure: 取り消すと LLM の子プロセスを止め、保存へ進まない") {
	const auto dir = std::filesystem::temp_directory_path() / ("pf-structure-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	std::filesystem::create_directories(dir);
	const auto bin = dir / "slow-llm";
	std::ofstream(bin) << "#!/bin/sh\nexec sleep 30\n";
	std::filesystem::permissions(bin, std::filesystem::perms::owner_all);
	::setenv("PRAEFORMA_CLAUDE_BIN", bin.c_str(), 1);

	pf::http::AppContext app;	//DB は無い。保存へ進めば、LlmCancelled ではない例外になる
	app.repo_root = dir;
	std::atomic<bool> cancel{ false };
	std::jthread later([&] {
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		cancel = true;
	});
	const auto began = std::chrono::steady_clock::now();
	bool cancelled = false;
	try {
		structure::propose(app, "p1", Json{ { "fragments", Json::array() }, { "domains", Json::array() } }, &cancel);
	} catch (const pf::routes::generation::LlmCancelled&) {
		cancelled = true;
	}
	CHECK(cancelled);
	CHECK(std::chrono::steady_clock::now() - began < std::chrono::seconds(10));
	std::filesystem::remove_all(dir);
}
#endif

PF_TEST_MAIN()
