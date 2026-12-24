// Domain: notion-sync
#pragma once
//lib/notion-sync.ts・notion-sync-pass.ts・notion-outbox-delivery.ts・notion-delivery-plan.ts: 同期の本体
#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "pf/areas/a04_notion_sync/notion_store.hpp"
#include "pf/http/app.hpp"
#include "pf/runtime/runtime.hpp"

namespace pf::notion {

//PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS。0 と未設定は「定期同期なし」。形が違えば std::invalid_argument
std::chrono::milliseconds interval_from(const std::optional<std::string>& value);

//planNotionCreate: 出典の一致したページから、作るか・結び付けるか・保留するかを決める
struct CreatePlan {
	enum class Kind { attach, hold, create } kind = Kind::create;
	std::string page_id;	//attach
};
CreatePlan plan_create(bool uncertain, const std::vector<std::string>& matches);

struct SyncResult {
	int imported = 0, published = 0, reported = 0, held = 0;
	std::optional<int> rejected_status;
	Json to_json() const;
};

class Sync {
public:
	Sync(const std::optional<std::string>& token, std::chrono::milliseconds interval, Clock now = system_now);

	Json status(const http::AppContext& app, const std::string& project_id);
	Json configure(const http::AppContext& app, const std::string& project_id, const std::string& actor, const SettingsInput& input);
	void allow_retry(const http::AppContext& app, const std::string& project_id, const std::string& actor, const std::string& kind, const std::string& entity_id);
	//periodic で、自動同期が外れているか設定した人が変わっていれば空
	std::optional<SyncResult> run(const http::AppContext& app, const std::string& project_id, const std::string& actor,
		const portus::FetchCancelFlag& cancel, bool periodic = false);
	//定期同期を始める (間隔か token が無ければ何もしない)
	void start(Runtime& runtime, const http::AppContext& app);

	double now() const { return now_(); }

private:
	std::unique_ptr<Http> http_;	//token が無ければ空
	std::chrono::milliseconds interval_;
	Clock now_;
};

}
