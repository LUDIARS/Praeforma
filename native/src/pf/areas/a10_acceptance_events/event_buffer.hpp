// Domain: acceptance-tracking
#pragma once
//server/src/lib/event-buffer.ts: run ごとに event をプロセスのメモリへ貯め、spec_acceptance.expression の式で合否を出す
#include <cstddef>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lapilli/json.hpp"

namespace pf::acceptance_events {

//payload は評価にも応答にも使わないので持たない
struct BufferedEvent {
	std::string name;
	double ts = 0;	//unix ms (届いた値)
};

struct EvalResult {
	std::string status;	//pass / fail / error
	std::optional<lapilli::Json> observed;
	//UTF-16 (JSON.parse の文言は文字の途中で切れることがある。v8_json_error.hpp を参照)
	std::optional<std::u16string> error_message;
};

//evalPattern。Node 版が TypeError を投げる式 (null・数・文字列、null の対象など) では std::runtime_error を投げる (500 になる)
EvalResult eval_pattern(const std::vector<BufferedEvent>& events, std::string_view expression_json);

//run ごとに新しいもの 5000 件まで。プロセスが終われば消える (Node 版と同じ)
//Thread-safety: thread-safe
class EventBuffers {
public:
	static constexpr std::size_t max_per_run = 5000;

	//足した後の件数を返す
	std::size_t append(const std::string& run_id, std::vector<BufferedEvent> events);
	std::vector<BufferedEvent> get(const std::string& run_id) const;
	void clear(const std::string& run_id);

private:
	mutable std::mutex mutex_;
	std::map<std::string, std::deque<BufferedEvent>> buffers_;
};

}
