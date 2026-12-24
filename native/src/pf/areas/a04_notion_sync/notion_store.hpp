// Domain: notion-sync
#pragma once
//db/notion-sync-settings.ts・notion-outbox.ts・notion-fragments.ts の Postgres 側。1 つの操作ごとに接続を借りる
//  (Notion の応答を待つ間、接続を持ち続けない)
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "pf/areas/a04_notion_sync/notion_content.hpp"
#include "pf/http/app.hpp"

namespace pf::notion {

struct Settings {
	std::string project_id, data_source_id, team;
	bool auto_sync = false;
	std::string actor_id, last_status;
	std::optional<std::string> last_run_at, retry_at;
};

struct OutboxKey {
	std::string project_id, data_source_id;
	std::string kind;	//sprint / spec / disposition
	std::string entity_id;
};

struct OutboxItem {
	OutboxKey key;
	std::string payload;
	std::optional<std::string> source_url, page_id;
	bool uncertain = false;	//作成を送ったが、相手に届いたか分からない
	bool delivered = false;
};

struct HeldDelivery {
	std::string kind, entity_id;
	std::optional<std::string> page_id, source_url;
};

struct Disposition {
	std::string fragment_id, page_id;
	bool rejected = false;
	std::optional<std::string> reason;
	std::string version;
};

struct KnownPages {
	std::set<std::string> page_ids, source_urls;
};

//classifyNotionFragment (lib/notion-fragment-input.ts)
struct ExistingFragment {
	std::string id, content;
};
struct FragmentDecision {
	enum class Kind { ignore, reuse, insert } kind = Kind::ignore;
	std::string fragment_id;	//reuse
	std::string event_id;		//insert
	std::optional<std::string> corrects;	//insert
};
FragmentDecision classify_fragment(const std::string& page_id, const std::string& edited_at, bool is_pf, const std::string& content,
	const std::optional<ExistingFragment>& previous, const std::optional<std::string>& existing);

class Store {
public:
	explicit Store(const http::AppContext& app) : app_(app) {}

	std::optional<Settings> settings(const std::string& project_id);
	//同じデータソースとチームを別の project が使っていれば 409 notion_board_team_in_use
	void write_settings(const std::string& project_id, const std::string& actor, const SettingsInput& input);
	std::vector<Settings> automatic_settings();
	bool can_sync(const std::string& project_id, const std::string& actor);
	void save_run(const std::string& project_id, const std::string& status, const std::optional<std::string>& retry_at);

	OutboxItem enqueue(const OutboxKey& key, const std::string& payload, const std::optional<std::string>& source_url,
		const std::optional<std::string>& page_id);
	void set_create_state(const OutboxKey& key, bool uncertain);
	void attach_page(const OutboxKey& key, const std::string& page_id);
	void finish_delivery(const OutboxItem& item);
	KnownPages known_pages(const std::string& data_source_id);
	void release_create(const OutboxKey& key);
	std::vector<HeldDelivery> held(const std::string& project_id, const std::string& data_source_id);

	std::optional<std::string> observed_version(const std::string& project_id, const std::string& page_id, const std::string& edited_at);
	struct Imported {
		std::string fragment_id;
		bool inserted = false;
	};
	std::optional<Imported> import_fragment(const std::string& project_id, const std::string& actor, const std::string& page_id,
		const std::string& edited_at, const std::string& content);
	std::vector<Disposition> dispositions(const std::string& project_id);

	Json requirements(const std::string& project_id);
	std::vector<Sprint> sprints(const std::string& project_id, int limit, int offset);

private:
	const http::AppContext& app_;
};

//withNotionProjectLock: 同じ project の設定・再送の許可・同期を 1 つずつにする。取れなければ 409 notion_sync_busy
//  プロセスの中の印と、Postgres の advisory lock (接続を 1 本占有。鍵は Node 版と同じなので移行中も Node と C++ をまたいで効く)
class ProjectLock {
public:
	ProjectLock(const http::AppContext& app, std::string project_id);
	~ProjectLock();
	ProjectLock(const ProjectLock&) = delete;
	ProjectLock& operator=(const ProjectLock&) = delete;

private:
	std::string project_id_;
	std::optional<db::Pool::Lease> connection_;
};

}
