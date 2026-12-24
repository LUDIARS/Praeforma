// Domain: notion-sync
#include "pf/areas/a04_notion_sync/notion_store.hpp"

#include <mutex>
#include <stdexcept>

#include "lapilli/text.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/numeric.hpp"
#include "pf/routes/planning_requirements.hpp"
#include "pf/routes/revision_task_submit.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::notion {

namespace {

using http::AppError;
using Value = std::optional<std::string>;
using Values = std::vector<Value>;

db::Statement prepare(db::Connection& db, const std::string& sql, const Values& args) {
	auto stmt = db.prepare(sql);
	for (std::size_t i = 0; i < args.size(); ++i) {
		const int index = static_cast<int>(i + 1);
		if (args[i]) stmt.bind_text(index, *args[i]);
		else stmt.bind_null(index);
	}
	return stmt;
}

std::vector<Values> select(db::Connection& db, const std::string& sql, const Values& args) {
	std::vector<Values> out;
	prepare(db, sql, args).for_each([&](const db::Row& row) {
		Values values;
		for (int i = 0; i < row.columns(); ++i) values.push_back(row.optional_text(i));
		out.push_back(std::move(values));
	});
	return out;
}

//versionBatch の affected: 1。1 行に当たらなければ 409 spec_version_conflict
void change_one(db::Connection& db, const std::string& sql, const Values& args) {
	if (select(db, sql + " RETURNING 1", args).size() != 1) throw AppError::conflict("spec_version_conflict");
}

std::string number(double value) { return lapilli::json::number_to_js_string(value); }

constexpr const char* kSettingsColumns = "s.project_id,s.data_source_id,s.team,s.auto_sync,s.configured_by,s.last_status,s.last_run_at,s.retry_at";

Settings to_settings(const Values& row) {
	return { row[0].value(), row[1].value(), row[2].value(), row[3] == "1", row[4].value(), row[5].value(), row[6], row[7] };
}

constexpr const char* kKeyColumns = "project_id,data_source_id,entity_kind,entity_id";
constexpr const char* kKeyWhere = "project_id=? AND data_source_id=? AND entity_kind=? AND entity_id=?";

//before + 鍵 + after の順に並べた引数
Values with_key(Values before, const OutboxKey& key, const Values& after = {}) {
	for (const std::string& part : { key.project_id, key.data_source_id, key.kind, key.entity_id }) before.push_back(part);
	before.insert(before.end(), after.begin(), after.end());
	return before;
}

}

FragmentDecision classify_fragment(const std::string& page_id, const std::string& edited_at, bool is_pf, const std::string& content,
	const std::optional<ExistingFragment>& previous, const std::optional<std::string>& existing) {
	using Kind = FragmentDecision::Kind;
	if (is_pf) return {};
	if (existing) return { Kind::reuse, *existing, "", std::nullopt };
	if (lapilli::text::js_trim(content).empty()) return {};
	if (previous && previous->content == content) return { Kind::reuse, previous->id, "", std::nullopt };
	const std::string version = lapilli::json::stringify(Json::array({ page_id, edited_at }));
	return { Kind::insert, "", "notion:" + routes::revision_tasks::raw_body_sha256(version), previous ? std::optional(previous->id) : std::nullopt };
}

std::optional<Settings> Store::settings(const std::string& project_id) {
	auto db = http::open_db(app_);
	const auto rows = select(*db, std::string("SELECT ") + kSettingsColumns + " FROM notion_sync_settings s WHERE project_id=?", { project_id });
	return rows.empty() ? std::nullopt : std::optional(to_settings(rows.front()));
}

void Store::write_settings(const std::string& project_id, const std::string& actor, const SettingsInput& input) {
	auto db = http::open_db(app_);
	try {
		change_one(*db, "INSERT INTO notion_sync_settings(project_id,data_source_id,team,auto_sync,configured_by) "
			"VALUES(?,?,?,?,?) ON CONFLICT(project_id) DO UPDATE SET data_source_id=excluded.data_source_id,"
			"team=excluded.team,auto_sync=excluded.auto_sync,configured_by=excluded.configured_by",
			{ project_id, input.data_source_id, input.team, input.auto_sync ? "1" : "0", actor });
	} catch (const AppError&) {
		throw;
	} catch (const std::exception&) {
		//一意制約の違反か。文言はサーバの言語で変わるので、相手の行があるかで見る
		if (!select(*db, "SELECT 1 FROM notion_sync_settings WHERE data_source_id=? AND team=? AND project_id<>?",
			{ input.data_source_id, input.team, project_id }).empty()) throw AppError::conflict("notion_board_team_in_use");
		throw;
	}
}

std::vector<Settings> Store::automatic_settings() {
	auto db = http::open_db(app_);
	std::vector<Settings> out;
	for (const Values& row : select(*db, std::string("SELECT ") + kSettingsColumns + " FROM notion_sync_settings s JOIN projects p ON p.id=s.project_id "
		"JOIN project_members m ON m.project_id=s.project_id AND m.user_id=s.configured_by "
		"WHERE s.auto_sync=1 AND p.deleted_at IS NULL AND m.role IN ('owner','planner') ORDER BY s.last_run_at, s.project_id", {}))
		out.push_back(to_settings(row));
	return out;
}

bool Store::can_sync(const std::string& project_id, const std::string& actor) {
	auto db = http::open_db(app_);
	return !select(*db, "SELECT m.user_id FROM project_members m JOIN projects p ON p.id=m.project_id "
		"WHERE m.project_id=? AND m.user_id=? AND m.role IN ('owner','planner') AND p.deleted_at IS NULL", { project_id, actor }).empty();
}

void Store::save_run(const std::string& project_id, const std::string& status, const std::optional<std::string>& retry_at) {
	auto db = http::open_db(app_);
	change_one(*db, "UPDATE notion_sync_settings SET last_status=?,last_run_at=?,retry_at=? WHERE project_id=?",
		{ status, http::now_timestamp(), retry_at, project_id });
}

OutboxItem Store::enqueue(const OutboxKey& key, const std::string& payload, const std::optional<std::string>& source_url,
	const std::optional<std::string>& page_id) {
	auto db = http::open_db(app_);
	const std::string columns = kKeyColumns;
	prepare(*db, "INSERT INTO notion_sync_outbox(" + columns + ",payload,source_url,page_id) VALUES(?,?,?,?,?,?,?) "
		"ON CONFLICT(" + columns + ") DO UPDATE SET payload=excluded.payload WHERE notion_sync_outbox.payload<>excluded.payload",
		with_key({}, key, { payload, source_url, page_id })).run();
	const auto rows = select(*db, std::string("SELECT payload,source_url,page_id,create_state,delivered_payload FROM notion_sync_outbox WHERE ") + kKeyWhere,
		with_key({}, key));
	if (rows.empty()) throw std::runtime_error("notion_outbox_missing");
	const Values& row = rows.front();
	return { key, row[0].value(), row[1], row[2], row[3] == "uncertain", row[0] == row[4] };
}

void Store::set_create_state(const OutboxKey& key, bool uncertain) {
	auto db = http::open_db(app_);
	change_one(*db, std::string("UPDATE notion_sync_outbox SET create_state=? WHERE ") + kKeyWhere + " AND create_state=?",
		with_key({ uncertain ? "uncertain" : "ready" }, key, { uncertain ? "ready" : "uncertain" }));
}

void Store::attach_page(const OutboxKey& key, const std::string& page_id) {
	auto db = http::open_db(app_);
	change_one(*db, std::string("UPDATE notion_sync_outbox SET page_id=?,create_state='ready' WHERE ") + kKeyWhere + " AND page_id IS NULL",
		with_key({ page_id }, key));
}

void Store::finish_delivery(const OutboxItem& item) {
	auto db = http::open_db(app_);
	change_one(*db, std::string("UPDATE notion_sync_outbox SET delivered_payload=?,create_state='ready' WHERE ") + kKeyWhere + " AND payload=?",
		with_key({ item.payload }, item.key, { item.payload }));
}

KnownPages Store::known_pages(const std::string& data_source_id) {
	auto db = http::open_db(app_);
	KnownPages out;
	for (const Values& row : select(*db, "SELECT page_id,source_url FROM notion_sync_outbox WHERE data_source_id=? AND entity_kind IN ('sprint','spec')", { data_source_id })) {
		if (row[0]) out.page_ids.insert(*row[0]);
		if (row[1]) out.source_urls.insert(*row[1]);
	}
	return out;
}

void Store::release_create(const OutboxKey& key) {
	auto db = http::open_db(app_);
	change_one(*db, std::string("UPDATE notion_sync_outbox SET create_state='ready' WHERE ") + kKeyWhere +
		" AND create_state='uncertain' AND delivered_payload IS NULL AND (entity_kind='disposition' OR page_id IS NULL)", with_key({}, key));
}

std::vector<HeldDelivery> Store::held(const std::string& project_id, const std::string& data_source_id) {
	auto db = http::open_db(app_);
	std::vector<HeldDelivery> out;
	for (const Values& row : select(*db, "SELECT entity_kind,entity_id,page_id,source_url FROM notion_sync_outbox "
		"WHERE project_id=? AND data_source_id=? AND create_state='uncertain' ORDER BY entity_kind,entity_id", { project_id, data_source_id }))
		out.push_back({ row[0].value(), row[1].value(), row[2], row[3] });
	return out;
}

std::optional<std::string> Store::observed_version(const std::string& project_id, const std::string& page_id, const std::string& edited_at) {
	auto db = http::open_db(app_);
	const auto rows = select(*db, "SELECT fragment_id FROM notion_fragment_versions WHERE project_id=? AND page_id=? AND edited_at=?", { project_id, page_id, edited_at });
	return rows.empty() ? std::nullopt : rows.front()[0];
}

std::optional<Store::Imported> Store::import_fragment(const std::string& project_id, const std::string& actor, const std::string& page_id,
	const std::string& edited_at, const std::string& content) {
	const auto existing = observed_version(project_id, page_id, edited_at);
	auto db = http::open_db(app_);
	const auto latest = select(*db, "SELECT f.id,f.content,v.edited_at FROM notion_fragment_versions v "
		"JOIN spec_fragments f ON f.id=v.fragment_id AND f.project_id=v.project_id "
		"WHERE v.project_id=? AND v.page_id=? ORDER BY v.edited_at DESC LIMIT 1", { project_id, page_id });
	const auto previous = latest.empty() ? std::nullopt : std::optional(ExistingFragment{ latest[0][0].value(), latest[0][1].value() });
	const FragmentDecision decision = classify_fragment(page_id, edited_at, false, content, previous, existing);
	if (decision.kind == FragmentDecision::Kind::ignore) return std::nullopt;
	if (existing) return Imported{ *existing, false };
	if (!latest.empty() && latest[0][2].value() > edited_at) return Imported{ previous->id, false };
	const bool insert = decision.kind == FragmentDecision::Kind::insert;
	const std::string fragment_id = insert ? http::new_ulid() : decision.fragment_id;
	routes::in_transaction(*db, [&] {
		if (insert) change_one(*db, "INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by,created_at) VALUES(?,?,?,'notion',?,?,?)",
			{ fragment_id, project_id, content, decision.event_id, actor, http::now_timestamp() });
		change_one(*db, "INSERT INTO notion_fragment_versions(project_id,page_id,edited_at,fragment_id,corrects_fragment_id) VALUES(?,?,?,?,?)",
			{ project_id, page_id, edited_at, fragment_id, decision.corrects });
	});
	return Imported{ fragment_id, insert };
}

std::vector<Disposition> Store::dispositions(const std::string& project_id) {
	auto db = http::open_db(app_);
	std::vector<Disposition> out;
	for (const Values& row : select(*db, "SELECT DISTINCT v.fragment_id,v.page_id,r.disposition,r.reason,s.confirmed_version "
		"FROM notion_fragment_versions v JOIN spec_reconstruction_fragments r ON r.fragment_id=v.fragment_id "
		"JOIN spec_reconstructions s ON s.id=r.reconstruction_id AND s.project_id=v.project_id "
		"WHERE v.project_id=? AND s.confirmed_version IS NOT NULL ORDER BY v.fragment_id", { project_id }))
		out.push_back({ row[0].value(), row[1].value(), row[2] == "rejected", row[3], row[4].value() });
	return out;
}

Json Store::requirements(const std::string& project_id) {
	auto db = http::open_db(app_);
	return routes::read_planning_requirements(*db, project_id);
}

std::vector<Sprint> Store::sprints(const std::string& project_id, int limit, int offset) {
	auto db = http::open_db(app_);
	std::vector<Sprint> out;
	const auto count = [](const Value& value) { return value ? to_number(*value) : 0; };
	//lib/spec-sprint-store.ts の listSprints (routes/fragment_core.cpp と同じ問い合わせ)
	for (const Values& row : select(*db, "SELECT s.id,s.project_id,s.title,s.goal,COUNT(f.id),"
		"SUM(CASE WHEN f.implementation_state='implemented' THEN 1 ELSE 0 END),"
		"SUM(CASE WHEN f.implementation_state='unimplemented' THEN 1 ELSE 0 END),"
		"SUM(CASE WHEN f.implementation_state='unverified' THEN 1 ELSE 0 END),"
		"SUM(CASE WHEN r.fragment_id IS NOT NULL THEN 1 ELSE 0 END),"
		"SUM(CASE WHEN f.id IS NOT NULL AND r.fragment_id IS NULL AND f.implementation_state<>'implemented' THEN 1 ELSE 0 END) "
		"FROM spec_sprints s LEFT JOIN spec_sprint_fragments sf ON sf.sprint_id=s.id LEFT JOIN spec_fragments f ON f.id=sf.fragment_id "
		"LEFT JOIN spec_reconstruction_fragments r ON r.fragment_id=f.id WHERE s.project_id=? "
		"GROUP BY s.id,s.project_id,s.title,s.goal,s.created_by,s.created_at ORDER BY s.created_at DESC, s.id DESC LIMIT ? OFFSET ?",
		{ project_id, number(limit), number(offset) }))
		out.push_back({ row[0].value(), row[1].value(), row[2].value(), row[3].value(), count(row[4]), count(row[5]), count(row[6]), count(row[7]), count(row[8]), count(row[9]) });
	return out;
}

namespace {

//同時に走るのは Node 版のプールの上限 (db/connection.ts の max: 20) の半分まで
constexpr std::size_t max_active = 10;
std::mutex g_active_mutex;
std::set<std::string> g_active;

}

ProjectLock::ProjectLock(const http::AppContext& app, std::string project_id) : project_id_(std::move(project_id)) {
	{
		std::lock_guard lock(g_active_mutex);
		if (g_active.size() >= max_active || !g_active.insert(project_id_).second) throw AppError::conflict("notion_sync_busy");
	}
	try {
		auto connection = http::open_db(app);
		const auto rows = select(*connection, "SELECT pg_try_advisory_lock(hashtextextended(?, 0)) AS locked", { "praeforma:notion:" + project_id_ });
		if (rows.at(0)[0] != "t") throw AppError::conflict("notion_sync_busy");
		connection_ = std::move(connection);
	} catch (...) {
		std::lock_guard lock(g_active_mutex);
		g_active.erase(project_id_);
		throw;
	}
}

ProjectLock::~ProjectLock() {
	try {
		select(**connection_, "SELECT pg_advisory_unlock(hashtextextended(?, 0))", { "praeforma:notion:" + project_id_ });
	} catch (const std::exception&) {
		//ロックを持ったままの接続を使い回さない。トランザクションの途中の接続は db::Pool が閉じる
		try {
			(*connection_)->exec("BEGIN");
		} catch (const std::exception&) {
		}
	}
	connection_.reset();
	std::lock_guard lock(g_active_mutex);
	g_active.erase(project_id_);
}

}
