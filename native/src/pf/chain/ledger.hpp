// Domain: native-server
#pragma once
//チェーンの台帳: 受け付けた要求と、封筒の最後の姿を DB に残す (表は spec/schema/service-chains.md)
//  受付・規定時間・push・保持の決まりは portus::ChainHost が持つ。ここは、その save・forget・起動時の restore だけを受け持つ
//  使う順: 起動時に restore → 受付を始める → ChainHostOutput の save で save、forget で forget
//  Thread-safety: thread-safe (接続は呼ばれるたびに Pool から借りる)
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

#include "pf/db/pg.hpp"
#include "portus/chain_host.hpp"
#include "portus/log.hpp"

namespace pf::chain {

class Ledger {
public:
	explicit Ledger(std::shared_ptr<db::Pool> pool, portus::Logger log = portus::Logger()) : pool_(std::move(pool)), log_(std::move(log)) {}

	//書けたら true。書けなければ false で、呼ぶ側は封筒を送らずにやり直す
	//  もう新しい姿が残っていれば、書かずに true
	[[nodiscard]] bool save(const portus::ChainRecord& record) noexcept;
	//識別の記録も要らなくなった。消せなくても、次の起動で消える
	void forget(const portus::ChainKey& key) noexcept;

	struct Restored {
		std::size_t accepted = 0;	//accept が受けた数
		std::size_t refused = 0;	//読めないか、accept が断った数。行は残し、期限が来たら消す
		std::size_t expired = 0;	//保存の期限が過ぎて消した数
	};
	//受付を始める前に一度だけ呼ぶ。失敗は例外 (台帳を読めないまま受け付けると、同じ要求を二度動かす)
	Restored restore(std::int64_t now_ms, const std::function<bool(const portus::ChainRecord&)>& accept);

private:
	std::shared_ptr<db::Pool> pool_;
	portus::Logger log_;
};

}
