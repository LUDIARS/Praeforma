// Domain: spec-authoring
//体系の組み立てのチェーンを、portus::ChainHost の上で通しで動かす。DB は使い捨て、LLM は偽の CLI (tests/db-tests.mjs が渡す)
//  受け入れケースは spec/interface/spec-structure.md の spec.structure.compose
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <fstream>
#include <mutex>

#include "pf/areas/a11_structure/compose.hpp"
#include "pf/http/app_error.hpp"
#include "test_db.hpp"

using portus::ChainKey;
using portus::ChainState;
using portus::ChainUnit;
using portus::Json;
using portus::UnitStatus;
namespace structure = pf::structure;

namespace {

const ChainKey kKey{ "concordia", "c-1", "1" };

void reply_with(const std::string& text) { std::ofstream(std::getenv("PF_TEST_LLM_REPLY"), std::ios::binary | std::ios::trunc) << text; }

//台帳と、それを一つの錠で進める口。受付の決まりは Celeritas の ChainService と同じ順にする
struct Desk {
	explicit Desk(pf::http::AppContext& app)
		: composer(app, [this](const ChainKey& key, const std::function<void(portus::ChainTree&, std::int64_t)>& act) { return advance(key, act); }) {}

	bool advance(const ChainKey& key, const std::function<void(portus::ChainTree&, std::int64_t)>& act) {
		const std::lock_guard lock(mutex);
		auto* tree = host.tree(key);
		if (!tree) return false;
		act(*tree, now);
		host.flush(key, now, out);
		changed.notify_all();
		return true;
	}
	void start(structure::ComposeRequest request, std::size_t unit_limit = 256) {
		{
			const std::lock_guard lock(mutex);
			portus::ChainContext context;
			context.chain = kKey.chain;
			context.unit_limit = unit_limit;
			auto operation = structure::compose_operation(0x7001);
			operation.durable = false;	//保存は chain_ledger_tests で見る
			const auto admission = host.accept({ kKey.service, "" }, operation, context, std::string(64, 'd'), portus::ChainDestination{ 1, 1 }, now, out);
			CHECK(admission.kind == portus::ChainAdmission::Kind::started);
		}
		composer.begin(kKey, std::move(request));
	}
	//条件を満たすまで待って、その時の封筒を返す
	portus::ChainEnvelope wait(const std::function<bool(const portus::ChainTree&)>& ready) {
		std::unique_lock lock(mutex);
		CHECK(changed.wait_for(lock, std::chrono::seconds(20), [&] { return ready(*host.tree(kKey)); }));
		return host.tree(kKey)->envelope();
	}
	portus::ChainEnvelope finish() {
		return wait([](const portus::ChainTree& tree) { return tree.finished(); });
	}
	//期限か取消の後、止めるべき単位を知らせる
	void stop_with(const std::function<void(portus::ChainTree&)>& act) {
		std::vector<std::string> stops;
		advance(kKey, [&](portus::ChainTree& tree, std::int64_t) {
			act(tree);
			stops = tree.take_stops();
		});
		CHECK(!stops.empty());
		composer.stop(kKey);
	}

	std::mutex mutex;
	std::condition_variable changed;
	portus::ChainHost host;
	portus::ChainHostOutput out;
	std::int64_t now = 0;
	structure::Composer composer;	//先に止まる
};

const ChainUnit* unit(const portus::ChainEnvelope& envelope, const std::string& name, const std::string& key = "") {
	for (const auto& row : envelope.trace)
		if (row.name == name && row.key == key) return &row;
	return nullptr;
}

std::string status(const portus::ChainEnvelope& envelope, const std::string& name, const std::string& key = "") {
	const auto* row = unit(envelope, name, key);
	return row ? std::string(portus::to_string(row->status)) + (row->error ? ":" + row->error->kind : "") : "none";
}

std::string text(pf::db::Connection& db, const std::string& sql) {
	auto stmt = db.prepare(sql);
	return stmt.first([](const pf::db::Row& row) { return std::string(row.text(0)); }).value_or("");
}

//仕様と断片と案の状態。確定しない限り、案の数だけが変わる
std::string state_of(pf::db::Connection& db) {
	return text(db, "SELECT concat_ws('/',(SELECT string_agg(id||version||title,',' ORDER BY id) FROM specs),(SELECT string_agg(id||revision,',' ORDER BY id) FROM spec_fragments),"
		"(SELECT count(*) FROM spec_reconstruction_fragments))");
}

pf::http::AppContext context() {
	pf::http::AppContext app;
	app.db.ok = true;
	app.pool = std::make_shared<pf::db::Pool>(pf_test::database_url());
	app.repo_root = std::filesystem::temp_directory_path();
	return app;
}

const std::string kPlan = R"({"changes":[{"specId":"s1","domainId":"d1","title":"直した仕様","description":"説明","fragmentIds":["f1"],"rationale":"断片による"}],"deferred":[]})";

void seed(pf::db::Connection& db) {
	db.exec("TRUNCATE projects CASCADE");
	db.exec("INSERT INTO projects(id,name,org_id,owner_user_id) VALUES('p','試し','o','u')");
	db.exec("INSERT INTO domains(id,project_id,name) VALUES('d1','p','核')");
	db.exec("INSERT INTO specs(id,project_id,code,title,created_by) VALUES('s1','p','A-1','元の仕様','u')");
	db.exec("INSERT INTO spec_targets(spec_id,kind,ref_id) VALUES('s1','domain','d1')");
	db.exec("INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by) VALUES('f1','p','扉を開ける','pf','e1','u')");
	for (int i = 0; i < 40; ++i) {
		const std::string id = (i < 10 ? "l0" : "l") + std::to_string(i);
		db.exec("INSERT INTO layouts(id,project_id,name,kind) VALUES('" + id + "','p','" + id + "','screen')");
	}
	db.exec("INSERT INTO spec_targets(spec_id,kind,ref_id) VALUES('s1','layout','l39')");
}

}

DB_TEST_CASE("compose: 五つの段が順に終わり、案は未確定のまま残る") {
	seed(db);
	reply_with(kPlan);
	auto app = context();
	const std::string before = state_of(db);
	Desk desk(app);
	desk.start({ "p", "", std::nullopt });
	const auto done = desk.finish();
	CHECK(done.state == ChainState::succeeded);
	CHECK_EQ(done.trace.size(), std::size_t{ 5 + 32 });
	for (const char* name : { "spec-check", "fragments", "structure", "scene-graph" }) CHECK_EQ(status(done, name), "succeeded");
	CHECK_EQ(unit(done, "fragments")->after, unit(done, "spec-check")->unit);
	CHECK_EQ(unit(done, "scene-graph")->after, unit(done, "structure")->unit);
	CHECK(unit(done, "structure")->effect == portus::UnitEffect::committed);
	//案が触れるシーン (並びでは最後) を先に選び、残りは地図の並びで 32 件まで
	CHECK_EQ(status(done, "scene-detail", "l39"), "succeeded");
	CHECK_EQ(status(done, "scene-detail", "l30"), "succeeded");
	CHECK_EQ(status(done, "scene-detail", "l31"), "none");
	const Json& graph = *unit(done, "scene-graph")->result;
	CHECK_EQ(graph.at("omitted").items().size(), std::size_t{ 8 });
	CHECK_EQ(graph.at("code").as_string(), "unconfigured");
	CHECK_EQ(unit(done, "scene-detail", "l39")->result->at("changes").dump(), "[0]");
	const Json& data = *done.data;
	CHECK_EQ(data.at("changes").as_number(), 1.0);
	CHECK_EQ(data.at("scenes").as_number(), 32.0);
	CHECK_EQ(data.at("failedScenes").dump(), "[]");
	CHECK_EQ(data.at("proposal").as_string(), text(db, "SELECT id FROM spec_reconstructions WHERE confirmed_version IS NULL"));
	CHECK_EQ(state_of(db), before);
}

DB_TEST_CASE("compose: 頼まれたシーンだけを返し、無いシーンはその単位だけが失敗する") {
	seed(db);
	reply_with(kPlan);
	auto app = context();
	{
		Desk desk(app);
		desk.start({ "p", "", std::vector<std::string>{ "l01", "gone", "l01" } });
		const auto done = desk.finish();
		CHECK(done.state == ChainState::succeeded);
		CHECK_EQ(done.trace.size(), std::size_t{ 7 });
		CHECK_EQ(status(done, "scene-detail", "l01"), "succeeded");
		CHECK_EQ(status(done, "scene-detail", "gone"), "failed:scene-not-found");
		CHECK_EQ(done.data->at("failedScenes").dump(), R"(["gone"])");
	}
	{
		Desk desk(app);
		desk.start({ "p", "", std::vector<std::string>{} });
		CHECK_EQ(desk.finish().trace.size(), std::size_t{ 5 });
	}
	//使ってよい単位が足りなければ、詳細の数を減らす
	Desk desk(app);
	desk.start({ "p", "", std::nullopt }, 8);
	const auto done = desk.finish();
	CHECK(done.state == ChainState::succeeded);
	CHECK_EQ(done.trace.size(), std::size_t{ 8 });
}

DB_TEST_CASE("compose: 前の段が失敗したら後ろは始めず、案も増えない") {
	auto app = context();
	const auto run = [&](const std::string& reply) {
		reply_with(reply);
		Desk desk(app);
		desk.start({ "p", "", std::nullopt });
		return desk.finish();
	};
	seed(db);
	auto done = run("体系は作れません");
	CHECK(done.state == ChainState::failed);
	CHECK_EQ(status(done, "fragments"), "succeeded");
	CHECK_EQ(status(done, "structure"), "failed:llm-bad-output");
	CHECK_EQ(status(done, "scene-graph"), "skipped");
	CHECK_EQ(status(done, "spec-structure"), "failed:child-failed");
	//断片を漏らした案
	done = run(R"({"changes":[],"deferred":[]})");
	CHECK_EQ(status(done, "structure"), "failed:llm-bad-output");

	db.exec("DELETE FROM spec_fragments");
	done = run(kPlan);
	CHECK_EQ(status(done, "fragments"), "failed:no-pending-fragments");
	CHECK_EQ(status(done, "structure"), "skipped");

	db.exec("TRUNCATE projects CASCADE");
	db.exec("INSERT INTO projects(id,name,org_id,owner_user_id) VALUES('p','空','o','u')");
	done = run(kPlan);
	CHECK_EQ(status(done, "spec-check"), "failed:domain-required");
	CHECK_EQ(status(done, "fragments"), "skipped");
	CHECK_EQ(text(db, "SELECT count(*) FROM spec_reconstructions"), "0");
}

DB_TEST_CASE("compose: LLM の途中で取り消すか期限が来たら、子プロセスを止めて案を残さない") {
	seed(db);
	reply_with("wait");
	auto app = context();
	for (const bool cancelled : { true, false }) {
		const auto began = std::chrono::steady_clock::now();
		{
			Desk desk(app);
			desk.start({ "p", "", std::nullopt });
			desk.wait([](const portus::ChainTree& tree) {
				const auto rows = tree.envelope();
				return status(rows, "structure") == "running";
			});
			//同じ project の二つ目は断る
			bool busy = false;
			try {
				desk.composer.begin({ "concordia", "c-2", "1" }, { "p", "", std::nullopt });
			} catch (const pf::http::AppError& e) {
				busy = e.status() == 429;
			}
			CHECK(busy);
			desk.stop_with([&](portus::ChainTree& tree) { cancelled ? tree.cancel(1) : tree.expire(1); });
			const auto done = desk.finish();
			CHECK(done.state == (cancelled ? ChainState::cancelled : ChainState::timed_out));
			CHECK_EQ(status(done, "structure"), cancelled ? "cancelled" : "timed_out");
			CHECK_EQ(status(done, "scene-graph"), "skipped");
		}
		CHECK(std::chrono::steady_clock::now() - began < std::chrono::seconds(20));
	}
	CHECK_EQ(text(db, "SELECT count(*) FROM spec_reconstructions"), "0");
	//終わった後は、同じ project をまた始められる
	reply_with(kPlan);
	Desk desk(app);
	desk.start({ "p", "", std::nullopt });
	CHECK(desk.finish().state == ChainState::succeeded);
}

DB_TEST_CASE("compose: 受け付ける前に、project とスプリントがあるかを見る") {
	seed(db);
	CHECK(structure::compose_target_exists(db, { "p", "", std::nullopt }));
	CHECK(!structure::compose_target_exists(db, { "other", "", std::nullopt }));
	CHECK(!structure::compose_target_exists(db, { "p", "no-such-sprint", std::nullopt }));
	db.exec("UPDATE projects SET deleted_at=now()");
	CHECK(!structure::compose_target_exists(db, { "p", "", std::nullopt }));
}

TEST_CASE("compose: 要求の形を確かめる") {
	const auto parse = [](const char* text) { return structure::parse_compose_request(Json::parse(text)); };
	const auto full = parse(R"({"ctx":{"chain":"c"},"project":"p","sprint":"s","scenes":["a","b"]})");
	CHECK(full.has_value());
	CHECK_EQ(full->sprint, "s");
	CHECK_EQ(full->scenes->size(), std::size_t{ 2 });
	CHECK(!parse(R"({"project":"p"})")->scenes.has_value());
	CHECK_EQ(parse(R"({"project":"p","scenes":[]})")->scenes->size(), std::size_t{ 0 });
	for (const char* bad : { "[]", "{}", R"({"project":""})", R"({"project":1})", R"({"project":"p","sprint":null})", R"({"project":"p","scenes":["a",1]})", R"({"project":"p","extra":"x"})" })
		CHECK(!parse(bad).has_value());
	Json many = Json::array();
	for (int i = 0; i < 33; ++i) many.push_back("s" + std::to_string(i));
	CHECK(!structure::parse_compose_request(Json::object({ { "project", "p" }, { "scenes", many } })).has_value());
}

PF_TEST_MAIN()
