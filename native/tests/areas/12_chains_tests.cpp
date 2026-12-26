// Domain: service-link
//体系の組み立てを、サービス間の接続から始めて、読み直し、取り消す。DB は使い捨て、LLM は偽の CLI (tests/db-tests.mjs が渡す)
//  組み立ての段の中身は 11_compose_tests.cpp で見る
#include <cstdlib>
#include <fstream>

#include <celeritas/chain_client.hpp>

#include "../test_db.hpp"
#include "12_link_stage.hpp"
#include "portus/chain_message.hpp"

using namespace link_test;
using portus::ChainState;
using portus::UnitStatus;

namespace {

constexpr std::uint16_t kCompose = 0x0608;
constexpr int kChainNotFound = 0x0407, kChainBusy = 0x040a;
const std::string kPlan = R"({"changes":[{"specId":"s1","domainId":"d1","title":"直した仕様","description":"説明","fragmentIds":["f1"],"rationale":"断片による"}],"deferred":[]})";

void reply_with(const std::string& text) { std::ofstream(std::getenv("PF_TEST_LLM_REPLY"), std::ios::binary | std::ios::trunc) << text; }

int proposals(pf::db::Connection& db) {
	auto stmt = db.prepare("SELECT count(*) FROM spec_reconstructions");
	return static_cast<int>(stmt.first([](const pf::db::Row& row) { return row.int64(0); }).value());
}

//チェーンの終わり方。待つのは呼ぶ側
struct Watch {
	std::mutex mutex;
	std::optional<celeritas::ChainEnd> end;
	ChainState state = ChainState::pending;
	std::optional<Json> data;
	bool composing = false;	//LLM を待っている

	celeritas::ChainEvents events() {
		celeritas::ChainEvents out;
		out.advanced = [this](const portus::ChainCall& call, const portus::ChainEnvelope&) {
			const std::lock_guard lock(mutex);
			for (const auto& [id, unit] : call.units()) composing = composing || (unit.name == "structure" && unit.status == UnitStatus::running);
		};
		out.ended = [this](const portus::ChainCall& call, celeritas::ChainEnd how, const std::optional<celeritas::Refused>&) {
			const std::lock_guard lock(mutex);
			state = call.state();
			data = call.data();
			end = how;
		};
		return out;
	}
	bool ended() {
		const std::lock_guard lock(mutex);
		return end.has_value();
	}
	bool waits_for_llm() {
		const std::lock_guard lock(mutex);
		return composing;
	}
};

struct Scene : Stage {
	std::unique_ptr<Caller> concordia;

	explicit Scene(pf::db::Connection& db) : Stage(std::make_shared<pf::db::Pool>(pf_test::database_url())) {
		db.exec("TRUNCATE projects CASCADE");
		db.exec("TRUNCATE service_chains");
		db.exec("INSERT INTO projects(id,name,org_id,owner_user_id) VALUES('p','試し','o','u')");
		db.exec("INSERT INTO project_members(id,project_id,user_id,role) VALUES('m1','p','planner','planner'),('m2','p','viewer','viewer'),('m3','p','other','planner')");
		db.exec("INSERT INTO domains(id,project_id,name) VALUES('d1','p','核')");
		db.exec("INSERT INTO specs(id,project_id,code,title,created_by) VALUES('s1','p','A-1','元の仕様','u')");
		db.exec("INSERT INTO spec_targets(spec_id,kind,ref_id) VALUES('s1','domain','d1')");
		db.exec("INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by) VALUES('f1','p','扉を開ける','pf','e1','u')");
		app.config.local_mode = false;
		app.repo_root = std::filesystem::temp_directory_path();
		config.writes = true;
		open();
		concordia = caller("concordia", { sl::kWriteScope });
		CHECK(wait_until([&] { return refusal("planner", kCompose, Json::object({ { "ctx", context("probe") } })) == code(Code::invalid_argument); }));
	}

	static Json context(const std::string& chain) {
		portus::ChainContext out;
		out.chain = chain;
		return portus::to_json(out);
	}
	static Json request(const std::string& chain) { return Json::object({ { "project", "p" }, { "ctx", context(chain) } }); }
	std::string proof(const std::string& user, const std::string& action = "spec.structure.compose") const {
		return cernere.proof("concordia", concordia->key.fingerprint, user, "login-" + user, { action });
	}
	int refusal(const std::string& user, std::uint16_t operation, const Json& params) const {
		return concordia->refusal(operation, token("concordia", *concordia), params, 1, proof(user));
	}
	portus::ChainEnvelope envelope(std::uint16_t operation, const Json& params) const {
		const auto answer = concordia->call(operation, token("concordia", *concordia), params, 1, proof("planner"));
		return portus::parse_chain_envelope(answer.body.value()).value.value();
	}
	static Json read(const std::string& chain) { return portus::to_json(portus::ReadChainRequest{ chain, "1", 0 }); }

	celeritas::ChainClient::Id start(celeritas::ChainClient& client, const std::string& chain, Watch& watch) const {
		celeritas::ChainRequest out;
		out.operation = kCompose;
		out.params = Json::object({ { "project", "p" } });
		out.context.chain = chain;
		out.timing.timeout_ms = 450000;
		out.durable = true;
		out.credentials = [this](std::uint16_t) { return celeritas::ChainCredentials{ token("concordia", *concordia), proof("planner") }; };
		return client.start(std::move(out), watch.events());
	}
};

const portus::ChainUnit* unit(const portus::ChainEnvelope& envelope, const std::string& name) {
	const auto it = std::ranges::find(envelope.trace, name, &portus::ChainUnit::name);
	return it == envelope.trace.end() ? nullptr : &*it;
}

}

DB_TEST_CASE("組み立て: 案を一つ作り、同じ要求の出し直しには同じ結果で答える") {
	Scene stage(db);
	reply_with(kPlan);
	Watch watch;
	celeritas::ChainClient client(stage.concordia->praeforma());
	stage.start(client, "c-1", watch);
	CHECK(wait_until([&] { return watch.ended(); }));
	CHECK(watch.end == celeritas::ChainEnd::Finished);
	CHECK(watch.state == ChainState::succeeded);
	CHECK_EQ(watch.data.value().at("changes").as_number(), 1.0);
	CHECK_EQ(proposals(db), 1);

	const auto again = stage.envelope(kCompose, Scene::request("c-1"));
	CHECK(again.state == ChainState::succeeded);
	CHECK_EQ(again.data.value().at("proposal").as_string(), watch.data.value().at("proposal").as_string());
	CHECK_EQ(proposals(db), 1);
	client.stop();
}

DB_TEST_CASE("組み立て: 権限と対象を、始める前に確かめる") {
	Scene stage(db);
	reply_with(kPlan);
	const Json params = Scene::request("c-1");
	CHECK_EQ(stage.refusal("viewer", kCompose, params), code(Code::forbidden));
	CHECK_EQ(stage.refusal("stranger", kCompose, params), code(Code::forbidden));
	const std::string token = stage.token("concordia", *stage.concordia);
	CHECK_EQ(stage.concordia->refusal(kCompose, token, params), code(Code::unauthenticated));
	CHECK_EQ(stage.concordia->refusal(kCompose, token, params, 1, stage.proof("planner", "spec.fragment.create")), code(Code::unauthenticated));
	Json other = params;
	other.set("sprint", "none");
	CHECK_EQ(stage.refusal("planner", kCompose, other), code(Code::not_found));
	other.set("sprint", 1);
	CHECK_EQ(stage.refusal("planner", kCompose, other), code(Code::invalid_argument));

	//読む権限だけの相手
	stage.cernere.put("concordia", { .key = stage.concordia->key.fingerprint, .inbound = true, .scopes = { sl::kReadScope } });
	CHECK(wait_until([&] { return stage.refusal("planner", kCompose, params) == code(Code::forbidden); }));
	CHECK_EQ(proposals(db), 0);
}

DB_TEST_CASE("組み立て: 動いている間は二つ目を断り、読み直せて、取り消せる") {
	Scene stage(db);
	reply_with("wait");
	Watch watch;
	celeritas::ChainClient client(stage.concordia->praeforma());
	const auto id = stage.start(client, "c-1", watch);
	CHECK(wait_until([&] { return watch.waits_for_llm(); }));
	CHECK_EQ(stage.refusal("planner", kCompose, Scene::request("c-2")), kChainBusy);
	CHECK_EQ(stage.refusal("other", portus::kReadChainOperation, Scene::read("c-1")), kChainNotFound);
	const auto now = stage.envelope(portus::kReadChainOperation, Scene::read("c-1"));
	CHECK(now.state == ChainState::pending);
	CHECK(unit(now, "fragments")->status == UnitStatus::succeeded);
	client.cancel(id, "not-needed");
	//読み直したので、続きは最後に読んだ所へ届く。終わりも読んで確かめる
	CHECK(wait_until([&] { return stage.envelope(portus::kReadChainOperation, Scene::read("c-1")).state == ChainState::cancelled; }));
	CHECK_EQ(proposals(db), 0);

	//空いたので、次は始まる
	reply_with(kPlan);
	Watch next;
	CHECK(wait_until([&] { return stage.refusal("planner", kCompose, Scene::request("c-2")) == 0; }));
	stage.start(client, "c-2", next);
	CHECK(wait_until([&] { return next.ended(); }));
	CHECK(next.state == ChainState::succeeded);
	CHECK_EQ(proposals(db), 1);
	client.stop();
}

DB_TEST_CASE("組み立て: ログアウトした利用者には渡さず、入り直せば読める") {
	Scene stage(db);
	reply_with("wait");
	Watch watch;
	celeritas::ChainClient client(stage.concordia->praeforma());
	stage.start(client, "c-1", watch);
	CHECK(wait_until([&] { return watch.waits_for_llm(); }));
	stage.cernere.revoke("login-planner");
	CHECK(wait_until([&] { return stage.refusal("planner", portus::kReadChainOperation, Scene::read("c-1")) == code(Code::unauthenticated)
		|| stage.refusal("planner", portus::kReadChainOperation, Scene::read("c-1")) == static_cast<int>(portus::ChainError::unauthenticated); }));
	const auto answer = stage.concordia->call(portus::kReadChainOperation, stage.token("concordia", *stage.concordia), Scene::read("c-1"), 1,
		stage.cernere.proof("concordia", stage.concordia->key.fingerprint, "planner", "login-new", { "spec.structure.compose" }));
	CHECK(portus::parse_chain_envelope(answer.body.value()).value.has_value());
	client.stop();
}

DB_TEST_CASE("組み立て: 再起動すると、途中だった物は interrupted で終わり、LLM を二度呼ばない") {
	Scene stage(db);
	reply_with("wait");
	{
		Watch watch;
		celeritas::ChainClient client(stage.concordia->praeforma());
		stage.start(client, "c-1", watch);
		CHECK(wait_until([&] { return watch.waits_for_llm(); }));
		client.stop();
	}
	stage.link.reset();
	reply_with(kPlan);
	stage.open();
	stage.cernere.put("concordia", { .key = stage.concordia->key.fingerprint, .inbound = true, .scopes = { sl::kWriteScope } });
	CHECK(wait_until([&] { return stage.refusal("planner", portus::kReadChainOperation, Scene::read("c-1")) == 0; }));
	for (const auto& [operation, params] : { std::pair(portus::kReadChainOperation, Scene::read("c-1")), std::pair(kCompose, Scene::request("c-1")) }) {
		const auto after = stage.envelope(operation, params);
		CHECK(after.state == ChainState::failed);
		CHECK_EQ(unit(after, "structure")->error.value().kind, std::string("interrupted"));
	}
	CHECK_EQ(proposals(db), 0);
}

PF_TEST_MAIN()
