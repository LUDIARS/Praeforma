// Domain: native-server
#include "pf/chain/ledger.hpp"

#include <exception>
#include <string>
#include <vector>

#include "portus/json.hpp"

namespace pf::chain {

namespace {

//記録に出してよい物だけ。利用者、要求の中身、結果は入れない
portus::Json place(const portus::ChainKey& key, const std::exception& e) {
	return portus::Json::object({ { "caller", key.service }, { "chain", key.chain }, { "call", key.call }, { "err", std::string(e.what()) } });
}

}

bool Ledger::save(const portus::ChainRecord& record) noexcept {
	try {
		auto lease = pool_->acquire();
		auto stmt = lease->prepare("INSERT INTO service_chains(caller,chain,call,operation,seq,record,keep_until_ms,updated_at) VALUES(?,?,?,?,?,?,?,now()) "
			"ON CONFLICT(caller,chain,call) DO UPDATE SET operation=excluded.operation,seq=excluded.seq,record=excluded.record,"
			"keep_until_ms=excluded.keep_until_ms,updated_at=excluded.updated_at WHERE service_chains.seq<=excluded.seq");
		stmt.bind_all(record.key.service, record.key.chain, record.key.call, static_cast<int>(record.operation), static_cast<std::int64_t>(record.envelope.seq),
			to_json(record).dump(), record.finished_at_ms.value_or(record.deadline_ms) + portus::kChainIdentityMs);
		stmt.run();
		return true;
	} catch (const std::exception& e) {
		log_.error("[chain ledger] could not save", place(record.key, e));
		return false;
	}
}

void Ledger::forget(const portus::ChainKey& key) noexcept {
	try {
		auto lease = pool_->acquire();
		auto stmt = lease->prepare("DELETE FROM service_chains WHERE caller=? AND chain=? AND call=?");
		stmt.bind_all(key.service, key.chain, key.call);
		stmt.run();
	} catch (const std::exception& e) {
		log_.warn("[chain ledger] could not forget", place(key, e));
	}
}

Ledger::Restored Ledger::restore(std::int64_t now_ms, const std::function<bool(const portus::ChainRecord&)>& accept) {
	auto lease = pool_->acquire();
	Restored out;
	auto expired = lease->prepare("DELETE FROM service_chains WHERE keep_until_ms<=? RETURNING 1");
	expired.bind_all(now_ms);
	expired.for_each([&](const db::Row&) { ++out.expired; });
	auto rows = lease->prepare("SELECT caller,chain,call,record FROM service_chains ORDER BY updated_at,caller,chain,call");
	rows.for_each([&](const db::Row& row) {
		const portus::ChainKey key{ std::string(row.text(0)), std::string(row.text(1)), std::string(row.text(2)) };
		bool taken = false;
		std::string problem;
		try {
			const auto parsed = portus::parse_chain_record(portus::Json::parse(row.text(3)));
			problem = parsed.problem;
			taken = parsed.value && parsed.value->key == key && accept(*parsed.value);
		} catch (const portus::JsonError& e) {
			problem = e.what();
		}
		++(taken ? out.accepted : out.refused);
		if (!taken)
			log_.warn("[chain ledger] could not restore", portus::Json::object({ { "caller", key.service }, { "chain", key.chain }, { "call", key.call }, { "problem", problem } }));
	});
	return out;
}

}
