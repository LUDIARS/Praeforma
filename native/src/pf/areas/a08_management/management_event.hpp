// Domain: management-events
#pragma once
//Concordia へ送る管理イベントの内容と送り先 (server/src/lib/management-event-payload.ts・management-events-client.ts)
//  自由記述・利用者・認証情報は入れない (spec/feature/cc-management-events.md)
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "pf/config.hpp"
#include "pf/events/management.hpp"
#include "portus/net.hpp"

namespace pf::management {

struct ManagementEvent {
	std::string event_key;
	std::string kind;
	std::string project_code;
	std::string target_key;
	std::string origin;
	std::string summary;
	std::int64_t observed_at = 0;	//Unix epoch ms

	std::string to_json() const;	//JSON.stringify(event) と同じ本文
};

//"YYYY-MM-DDTHH:MM:SS(.f+)Z" (toISOString と DB の to_char の形) → epoch ms。ほかの形は空
std::optional<std::int64_t> parse_iso_ms(std::string_view text);

//observed_at が無ければ now_ms を使う。時刻が読めなければ std::invalid_argument
ManagementEvent build_management_event(const events::ManagementChange& change, std::int64_t now_ms);

//送り先。無効 (未設定か off) なら空。形が違えば std::invalid_argument
std::optional<std::string> resolve_management_events_url(const EnvLookup& env = process_env);

enum class Delivery { delivered, refused, retry };
Delivery classify_management_event_status(int status);
//1 回送る。通信の失敗と時間切れ (5 秒) は retry
Delivery post_management_event(const std::string& url, const ManagementEvent& event, const portus::FetchCancelFlag& cancel);

}
