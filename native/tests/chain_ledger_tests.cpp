// Domain: native-server
//チェーンの台帳。portus::ChainHost と合わせて、保存、再起動、期限を通しで確かめる (DB を使う。tests/db-tests.mjs で動く)
#include <memory>

#include "pf/chain/ledger.hpp"
#include "test_db.hpp"

using portus::ChainHost;
using portus::ChainHostOutput;
using portus::ChainKey;
using portus::ChainOperation;
using portus::ChainState;
using portus::Json;

namespace {

const portus::ChainPeer kPeer{ "concordia", "user-1" };
const ChainKey kKey{ "concordia", "c-1", "1" };

ChainOperation operation() {
	ChainOperation out;
	out.operation = 0x7001;
	out.root_name = "spec-structure";
	out.timeout_ms = 60000;
	out.durable = true;
	return out;
}

std::string digest(const char* project) {
	return portus::chain_request_digest(0x7001, 1, Json::object({ { "project", project } }));
}

portus::ChainAdmission::Kind ask(ChainHost& host, const char* project, std::int64_t now, ChainHostOutput& out) {
	portus::ChainContext context;
	context.chain = kKey.chain;
	return host.accept(kPeer, operation(), context, digest(project), portus::ChainDestination{ 1, static_cast<std::uint32_t>(now + 1) }, now, out).kind;
}

//save に出た分を台帳へ書き、書けたら host へ知らせる
void keep(ChainHost& host, pf::chain::Ledger& ledger, std::int64_t now, ChainHostOutput& out) {
	const auto due = std::move(out.save);
	out.save.clear();
	for (const auto& key : due) {
		const auto record = host.record(key);
		CHECK(record.has_value());
		CHECK(ledger.save(*record));
		host.saved(key, record->envelope.seq, now, out);
	}
}

std::int64_t count(pf::db::Connection& db) {
	auto stmt = db.prepare("SELECT COUNT(*) FROM service_chains");
	return static_cast<std::int64_t>(stmt.first([](const pf::db::Row& row) { return row.number(0); }).value_or(-1));
}

}

DB_TEST_CASE("chain ledger: 途中で再起動したら interrupted で終え、同じ要求を二度動かさない") {
	const auto pool = std::make_shared<pf::db::Pool>(pf_test::database_url());
	pf::chain::Ledger ledger(pool);
	std::uint64_t sent = 0;
	{
		ChainHost host;
		ChainHostOutput out;
		CHECK(ask(host, "p", 0, out) == portus::ChainAdmission::Kind::started);
		auto* tree = host.tree(kKey);
		CHECK(tree->start("1", 0) == portus::ChainChange::ok);
		portus::UnitSpec unit;
		unit.name = "spec-check";
		unit.start = true;
		const auto added = tree->add("1", unit, 0);
		//結果に NUL があっても残せる (JSON の文字列の中では、逃がした形になる)
		CHECK(tree->set_result(added.unit, Json::object({ { "title", std::string("a\0b", 3) } })) == portus::ChainChange::ok);
		host.flush(kKey, 0, out);
		CHECK(out.frames.empty());
		keep(host, ledger, 1, out);
		host.poll(1001, out);
		keep(host, ledger, 1001, out);
		CHECK(!out.frames.empty());
		sent = host.record(kKey)->envelope.seq;
	}
	CHECK_EQ(count(db), 1);

	ChainHost host;
	ChainHostOutput out;
	auto restored = ledger.restore(2000, [&](const portus::ChainRecord& record) { return host.restore(record, operation(), 2000, out); });
	CHECK_EQ(restored.accepted, std::size_t{ 1 });
	keep(host, ledger, 2000, out);
	const auto record = host.record(kKey);
	CHECK(record->envelope.state == ChainState::failed);
	CHECK(record->envelope.seq > sent);
	CHECK(ask(host, "p", 2001, out) == portus::ChainAdmission::Kind::existing);
	CHECK(ask(host, "other", 2002, out) == portus::ChainAdmission::Kind::refused);

	//もう一度再起動しても、終わった姿のまま
	ChainHost again;
	restored = ledger.restore(3000, [&](const portus::ChainRecord& saved) {
		CHECK(saved.envelope.state == ChainState::failed);
		CHECK_EQ(saved.subject, "user-1");
		return again.restore(saved, operation(), 3000, out);
	});
	CHECK_EQ(restored.accepted, std::size_t{ 1 });

	//遅れて届いた古い姿で、新しい姿を上書きしない
	auto old = *record;
	old.envelope.seq = 1;
	CHECK(ledger.save(old));
	auto stmt = db.prepare("SELECT seq FROM service_chains");
	CHECK_EQ(stmt.first([](const pf::db::Row& row) { return row.number(0); }).value_or(0), static_cast<double>(record->envelope.seq));

	ledger.forget(kKey);
	CHECK_EQ(count(db), 0);
}

DB_TEST_CASE("chain ledger: 読めない行は飛ばして残し、期限が過ぎたら消す") {
	const auto pool = std::make_shared<pf::db::Pool>(pf_test::database_url());
	pf::chain::Ledger ledger(pool);
	db.exec("INSERT INTO service_chains(caller,chain,call,operation,seq,record,keep_until_ms) VALUES('concordia','broken','1',1,1,'{',5000),('concordia','old','1',1,1,'{}',1000)");
	const auto restored = ledger.restore(2000, [](const portus::ChainRecord&) { return true; });
	CHECK_EQ(restored.accepted, std::size_t{ 0 });
	CHECK_EQ(restored.refused, std::size_t{ 1 });
	CHECK_EQ(restored.expired, std::size_t{ 1 });
	CHECK_EQ(count(db), 1);
	(void)ledger.restore(5000, [](const portus::ChainRecord&) { return true; });
	CHECK_EQ(count(db), 0);
}

TEST_CASE("chain ledger: DB に書けなければ false で返す") {
	pf::chain::Ledger ledger(std::make_shared<pf::db::Pool>("postgres://nobody@127.0.0.1:1/none"));
	portus::ChainRecord record;
	record.key = kKey;
	record.envelope.seq = 1;
	CHECK(!ledger.save(record));
	ledger.forget(kKey);
	CHECK_THROWS(ledger.restore(0, [](const portus::ChainRecord&) { return true; }));
}

PF_TEST_MAIN()
