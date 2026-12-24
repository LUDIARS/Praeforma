// Domain: notion-sync
#include "pf/areas/a04_notion_sync/notion_sync.hpp"

#include <algorithm>
#include <concepts>
#include <cstdio>
#include <set>
#include <stdexcept>
#include <utility>

#include "lapilli/js_math.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a04_notion_sync/js_value.hpp"
#include "pf/events/management.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"

namespace pf::notion {

using http::AppError;

namespace {

Json or_null(const std::optional<std::string>& value) { return value ? Json(*value) : Json(nullptr); }

//送る前に「結果が分からない」と書く。応答を失っても、再起動の後も二重に作らない。断られたと分かったときだけ戻す
template <class F>
	requires std::invocable<F&>
auto create_once(Store& store, const OutboxItem& item, F&& send) {
	store.set_create_state(item.key, true);
	try {
		return send();
	} catch (const RequestError& e) {
		if (e.failure().kind != Failure::Kind::uncertain) store.set_create_state(item.key, false);
		throw;
	}
}

bool page_in_team(const Json& page, const std::string& team) {
	return js::equals(js::opt(js::opt(js::get(js::get(&page, "properties"), "チーム"), "select"), "name"), team);
}

bool removed(const Json& page) { return js::truthy(js::get(&page, "archived")) || js::truthy(js::get(&page, "in_trash")); }

//deliverNotionPublication。false は保留
bool deliver_publication(Store& store, Board& board, const std::string& team, const OutboxItem& item, Publication publication) {
	if (item.delivered) return true;
	if (!item.source_url) throw std::runtime_error("notion_outbox_source_missing");
	publication.source_url = *item.source_url;
	std::string page_id;
	bool created = false;
	if (item.page_id) {
		page_id = *item.page_id;
	} else {
		const CreatePlan plan = plan_create(item.uncertain, board.find_by_source(*item.source_url));
		if (plan.kind == CreatePlan::Kind::hold) return false;
		if (plan.kind == CreatePlan::Kind::attach) {
			page_id = plan.page_id;
		} else {
			page_id = create_once(store, item, [&] { return board.create(page_properties(publication, team, nullptr)); });
			created = true;
		}
		store.attach_page(item.key, page_id);
	}
	if (!created) {
		const Json page = board.page(page_id);
		if (removed(page) || !page_in_team(page, team)) return false;
		const Json* parent = js::get(&page, "parent");
		if (!js::equals(js::opt(parent, "type"), "data_source_id") || !js::equals(js::get(parent, "data_source_id"), item.key.data_source_id)) return false;
		board.update(page_id, page_properties(publication, std::nullopt, js::get(js::get(&page, "properties"), "タグ")));
	}
	write_requirements(board, page_id, item.key.entity_id, publication.body);
	store.finish_delivery(item);
	return true;
}

//deliverNotionDisposition。false は保留
bool deliver_disposition(Store& store, Board& board, const OutboxItem& item) {
	if (item.delivered) return true;
	if (!item.page_id || item.page_id->empty()) throw std::runtime_error("notion_outbox_page_missing");
	const std::string marker = "Pf 処理結果 · " + item.key.entity_id + "\n";
	const auto comments = board.comments(*item.page_id);
	if (std::none_of(comments.begin(), comments.end(), [&](const std::string& comment) { return comment.starts_with(marker); })) {
		if (item.uncertain) return false;
		create_once(store, item, [&] { board.comment(*item.page_id, notion_text(marker + item.payload)); });
	}
	store.finish_delivery(item);
	return true;
}

//syncNotionBoard: 1 つのボードの取り込み → 処理結果のコメント → 仕様 → スプリント
SyncResult sync_board(Store& store, Board& board, const std::string& origin, const Settings& settings, const std::string& actor) {
	const std::string& project_id = settings.project_id;
	SyncResult result;
	const auto pages = board.team_pages(settings.team);
	const KnownPages known = store.known_pages(settings.data_source_id);
	std::set<std::string> incoming;
	const auto published_page = [&](const std::string& id, const Json& page) {
		const auto source = js::text(js::opt(js::get(js::get(&page, "properties"), "出典"), "url"));
		return (source && is_pf_source(*source, origin)) || known.page_ids.contains(id) || (source && known.source_urls.contains(*source));
	};
	for (const Json& page : pages) {
		const std::string id = notion_id(js::get(&page, "id"));
		if (published_page(id, page)) continue;
		const auto edited = js::date_parse(js::get(&page, "last_edited_time"));
		if (!edited) throw RequestError::uncertain();
		const std::string edited_at = js::iso(*edited);
		if (store.observed_version(project_id, id, edited_at)) {
			incoming.insert(id);
			continue;
		}
		const std::string content = read_fragment_content(board, page);
		const Json latest = board.page(id);
		//カードを読んでから本文を読むまでに変わっていれば、次の回に読み直す
		if (js::date_parse(js::get(&latest, "last_edited_time")) != edited || removed(latest) || !page_in_team(latest, settings.team) || published_page(id, latest)) continue;
		incoming.insert(id);
		const auto imported = store.import_fragment(project_id, actor, id, edited_at, content);
		if (!imported || !imported->inserted) continue;
		++result.imported;
		events::publish_management_change({ "spec", "created", project_id, imported->fragment_id, "fragment:created", http::now_timestamp() });
	}

	const auto key = [&](const std::string& kind, const std::string& entity_id) {
		return OutboxKey{ project_id, settings.data_source_id, kind, entity_id };
	};
	//相手が断ったものは最初の status を残して次へ進む。429 と結果の分からない失敗は、この回を終える
	const auto deliver = [&](int& count, auto&& operation) {
		try {
			++(operation() ? count : result.held);
		} catch (const RequestError& e) {
			if (e.failure().kind != Failure::Kind::rejected) throw;
			if (!result.rejected_status) result.rejected_status = e.failure().status;
		}
	};
	const auto publish = [&](const std::string& kind, const std::string& id, const Publication& publication) {
		const OutboxItem item = store.enqueue(key(kind, id), publication.payload(), publication.source_url, std::nullopt);
		if (!item.delivered) deliver(result.published, [&] { return deliver_publication(store, board, settings.team, item, publication); });
	};

	for (const Disposition& disposition : store.dispositions(project_id)) {
		if (!incoming.contains(disposition.page_id)) continue;
		std::string payload = "Pf 仕様版 " + disposition.version + " · " + (disposition.rejected ? "棄却" : "統合");
		if (disposition.reason && !disposition.reason->empty()) payload += "\n" + *disposition.reason;
		const OutboxItem item = store.enqueue(key("disposition", disposition.fragment_id), payload, std::nullopt, disposition.page_id);
		if (!item.delivered) deliver(result.reported, [&] { return deliver_disposition(store, board, item); });
	}
	for (const Json& spec : store.requirements(project_id)) publish("spec", spec.at("id").get<std::string>(), spec_publication(origin, project_id, spec));
	constexpr int page_size = 100;
	for (int offset = 0;; offset += page_size) {
		const auto sprints = store.sprints(project_id, page_size, offset);
		for (const Sprint& sprint : sprints) publish("sprint", sprint.id, sprint_publication(origin, sprint));
		if (std::cmp_less(sprints.size(), page_size)) return result;
	}
}

}

std::chrono::milliseconds interval_from(const std::optional<std::string>& value) {
	if (!value || value->empty() || *value == "0") return std::chrono::milliseconds(0);
	const double seconds = value->find_first_not_of("0123456789") == std::string::npos ? lapilli::js_math::js_to_number(*value) : -1;
	if (seconds < 0 || seconds > 2147483) throw std::invalid_argument("Invalid PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS");
	return std::chrono::milliseconds(static_cast<long long>(seconds) * 1000);
}

CreatePlan plan_create(bool uncertain, const std::vector<std::string>& matches) {
	const std::set<std::string> ids(matches.begin(), matches.end());
	if (ids.size() == 1) return { CreatePlan::Kind::attach, *ids.begin() };
	if (uncertain || ids.size() > 1) return { CreatePlan::Kind::hold, "" };
	return { CreatePlan::Kind::create, "" };
}

Json SyncResult::to_json() const {
	Json out = Json::object();
	out["imported"] = imported;
	out["published"] = published;
	out["reported"] = reported;
	out["held"] = held;
	out["rejectedStatus"] = rejected_status ? Json(*rejected_status) : Json(nullptr);
	return out;
}

Sync::Sync(const std::optional<std::string>& token, std::chrono::milliseconds interval, Clock now) : interval_(interval), now_(std::move(now)) {
	const std::string trimmed = lapilli::text::js_trim(token.value_or(""));
	if (!trimmed.empty()) http_ = std::make_unique<Http>(trimmed, now_);
}

Json Sync::status(const http::AppContext& app, const std::string& project_id) {
	Store store(app);
	const auto stored = store.settings(project_id);
	Json out = Json::object();
	out["config"] = nullptr;
	if (stored) {
		Json config = Json::object();
		config["dataSourceId"] = stored->data_source_id;
		config["team"] = stored->team;
		config["autoSync"] = stored->auto_sync;
		out["config"] = std::move(config);
	}
	out["tokenConfigured"] = http_ != nullptr;
	out["periodicEnabled"] = interval_.count() > 0;
	out["lastStatus"] = stored ? stored->last_status : "idle";
	out["lastRunAt"] = stored ? or_null(stored->last_run_at) : Json(nullptr);
	out["retryAt"] = stored ? or_null(stored->retry_at) : Json(nullptr);
	out["uncertain"] = Json::array();
	if (stored) {
		for (const HeldDelivery& item : store.held(project_id, stored->data_source_id)) {
			Json entry = Json::object();
			entry["kind"] = item.kind;
			entry["entityId"] = item.entity_id;
			entry["pageId"] = or_null(item.page_id);
			entry["sourceUrl"] = or_null(item.source_url);
			out["uncertain"].push_back(std::move(entry));
		}
	}
	return out;
}

Json Sync::configure(const http::AppContext& app, const std::string& project_id, const std::string& actor, const SettingsInput& input) {
	{
		const ProjectLock lock(app, project_id);
		Store store(app);
		if (!store.can_sync(project_id, actor)) throw AppError::forbidden("role_required");
		store.write_settings(project_id, actor, input);
	}
	return status(app, project_id);
}

void Sync::allow_retry(const http::AppContext& app, const std::string& project_id, const std::string& actor, const std::string& kind, const std::string& entity_id) {
	const ProjectLock lock(app, project_id);
	Store store(app);
	if (!store.can_sync(project_id, actor)) throw AppError::forbidden("role_required");
	const auto config = store.settings(project_id);
	if (!config) throw AppError::conflict("notion_board_unconfigured");
	const auto waiting = store.held(project_id, config->data_source_id);
	if (std::none_of(waiting.begin(), waiting.end(), [&](const HeldDelivery& item) { return item.kind == kind && item.entity_id == entity_id; }))
		throw AppError::not_found("notion_delivery_not_held");
	store.release_create({ project_id, config->data_source_id, kind, entity_id });
}

std::optional<SyncResult> Sync::run(const http::AppContext& app, const std::string& project_id, const std::string& actor,
	const portus::FetchCancelFlag& cancel, bool periodic) {
	const ProjectLock lock(app, project_id);
	Store store(app);
	const auto stored = store.settings(project_id);
	if (!stored) throw AppError::conflict("notion_board_unconfigured");
	if (periodic && (!stored->auto_sync || actor != stored->actor_id)) return std::nullopt;
	if (!store.can_sync(project_id, actor)) throw AppError::forbidden("role_required");
	if (!http_) {
		store.save_run(project_id, "notion_token_unconfigured", stored->retry_at);
		throw AppError::conflict("notion_token_unconfigured");
	}
	const auto limited = [](const std::string& retry_at) {
		Json detail = Json::object();
		detail["retryAt"] = retry_at;
		return AppError("notion_rate_limited", 429, std::move(detail));
	};
	if (stored->retry_at && js::date_parse(*stored->retry_at).value_or(0) > now_()) throw limited(*stored->retry_at);

	SyncResult result;
	try {
		const auto origin = url_origin(app.config.public_url);
		if (!origin) throw std::runtime_error("PRAEFORMA_PUBLIC_URL is not an http(s) URL");
		Board board(*http_, stored->data_source_id, cancel);
		result = sync_board(store, board, *origin, *stored, actor);
	} catch (const RequestError& e) {
		const Failure& failure = e.failure();
		if (failure.kind == Failure::Kind::rate_limited) {
			const std::string retry_at = js::iso(failure.retry_at);
			store.save_run(project_id, "notion_rate_limited", retry_at);
			throw limited(retry_at);
		}
		if (failure.kind == Failure::Kind::rejected) {
			store.save_run(project_id, "notion_http_" + std::to_string(failure.status), std::nullopt);
			Json detail = Json::object();
			detail["status"] = failure.status;
			throw AppError("notion_rejected", 502, std::move(detail));
		}
		store.save_run(project_id, "notion_outcome_uncertain", std::nullopt);
		throw AppError("notion_outcome_uncertain", 502);
	} catch (const std::exception&) {
		store.save_run(project_id, "notion_sync_failed", std::nullopt);
		throw AppError::internal("notion_sync_failed");
	}
	store.save_run(project_id, result.rejected_status ? "notion_http_" + std::to_string(*result.rejected_status)
		: result.held > 0 ? "notion_delivery_held" : "ok", std::nullopt);
	return result;
}

void Sync::start(Runtime& runtime, const http::AppContext& app) {
	if (interval_.count() == 0 || !http_) return;
	const auto stopped = std::make_shared<std::atomic<bool>>(false);
	runtime.on_stop([stopped] { *stopped = true; });	//送信の待ちも打ち切る
	runtime.every("notion-sync", interval_, [this, &app, stopped] {
		std::vector<Settings> projects;
		try {
			projects = Store(app).automatic_settings();
		} catch (const std::exception&) {
			std::fprintf(stderr, "[notion-sync] periodic settings lookup failed\n");
			return;
		}
		for (const Settings& item : projects) {
			if (*stopped) return;
			try {
				run(app, item.project_id, item.actor_id, stopped, true);
			} catch (const AppError&) {
				//project ごとの結果は API の lastStatus に出る
			} catch (const std::exception&) {
				std::fprintf(stderr, "[notion-sync] periodic project sync failed\n");
			}
		}
	});
}

}
