// Domain: management-events
#include "pf/areas/a08_management/project_events.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>

#include "lapilli/js_math.hpp"
#include "lapilli/json.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a08_management/management_event.hpp"
#include "pf/db/rows.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/text/js_space.hpp"

namespace pf::management {

using namespace pf::http;
using portus::Reply;
using portus::RequestContext;

namespace {

struct AuditAction {
	std::string_view action;
	const char* kind;
	const char* title;
};
//出す操作 (DASHBOARD_AUDIT_ACTIONS)。設定変更などほかの操作は出さない
constexpr std::array<AuditAction, 15> kActions{ {
	{ "scene.save", "scene", "シーンを編集" },
	{ "layout.create", "scene", "シーンを追加" },
	{ "layout.update", "scene", "シーンを更新" },
	{ "layout.delete", "scene", "シーンを削除" },
	{ "layout.placements_replace", "scene", "シーンの配置を変更" },
	{ "transition.create", "transition", "遷移を追加" },
	{ "transition.update", "transition", "遷移を更新" },
	{ "transition.delete", "transition", "遷移を削除" },
	{ "spec.create", "spec", "体系仕様を追加" },
	{ "spec.update", "spec", "体系仕様を更新" },
	{ "spec.delete", "spec", "体系仕様を削除" },
	{ "spec.targets_replace", "spec", "仕様の対象を変更" },
	{ "object.create", "actor", "アクターを追加" },
	{ "object.update", "actor", "アクターを更新" },
	{ "object.delete", "actor", "アクターを削除" },
} };

constexpr std::size_t kSnippetUnits = 80;

//空白だけの値は無いのと同じ (値そのものは削らずに返す)
Text present(const Text& value) { return value && !lapilli::text::js_trim(*value).empty() ? value : std::nullopt; }

std::string json_text(std::string_view text) {
	std::string out;
	lapilli::json::append_json_string(out, text);
	return out;
}
std::string json_text_or_null(const Text& value) { return value ? json_text(*value) : "null"; }

//空白の並びを 1 つにして前後を除き、UTF-16 で 80 を超えたら切って「…」を付ける。JSON の文字列にして返す
std::string snippet_json(const Text& value) {
	if (!value) return "null";
	std::string line;
	for (const std::string& word : text::js_split_whitespace(*value)) line += (line.empty() ? "" : " ") + word;
	if (line.empty()) return "null";
	const std::u16string units = lapilli::text::to_utf16(line);
	if (units.size() <= kSnippetUnits) return json_text(line);
	std::u16string head = units.substr(0, kSnippetUnits);
	std::string half;
	if (head.back() >= 0xD800 && head.back() <= 0xDBFF) {
		char escaped[8];
		std::snprintf(escaped, sizeof escaped, "\\u%04x", static_cast<unsigned>(head.back()));
		half = escaped;
		head.pop_back();
	}
	std::string out = json_text(lapilli::text::to_utf8(head));
	out.pop_back();
	return out + half + "…\"";
}

struct Event {
	std::string id, at;
	std::string json;
};

Event make_event(std::string id, const char* kind, std::int64_t at_ms, const char* title, const std::string& detail_json, const Text& actor,
	const std::optional<std::pair<std::string, std::string>>& target) {
	Event event{ std::move(id), db::iso_from_ms(at_ms), {} };
	event.json = "{\"id\":" + json_text(event.id) + ",\"kind\":" + json_text(kind) + ",\"at\":" + json_text(event.at) + ",\"title\":" + json_text(title)
		+ ",\"detail\":" + detail_json + ",\"actor\":" + json_text_or_null(actor) + ",\"target\":"
		+ (target ? "{\"kind\":" + json_text(target->first) + ",\"id\":" + json_text(target->second) + "}" : "null") + "}";
	return event;
}

bool known_target(const std::string& kind) {
	return kind == "fragment" || kind == "spec" || kind == "layout" || kind == "transition" || kind == "object";
}

std::optional<std::int64_t> pg_time(const Text& text) {
	const auto ms = text ? db::v8_date_from_pg_timestamptz(*text) : std::nullopt;
	return ms ? std::optional(static_cast<std::int64_t>(*ms)) : std::nullopt;
}

//spec_version_logs.created_at は text。数字だけなら ms、ほかは ISO (toIso)
std::optional<std::int64_t> text_time(const Text& text) {
	if (!text || text->empty()) return std::nullopt;
	if (std::all_of(text->begin(), text->end(), [](char c) { return c >= '0' && c <= '9'; })) {
		const double ms = lapilli::js_math::js_to_number(*text);
		return ms <= 8.64e15 ? std::optional(static_cast<std::int64_t>(ms)) : std::nullopt;
	}
	return parse_iso_ms(*text);
}

Reply list_events(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	db::Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_role(db, pid, all_roles());
	const double limit = parse_event_limit(hono_query(ctx.raw_query, "limit"));

	std::vector<FragmentEventRow> fragments;
	auto stmt = db.prepare("SELECT id,content,source,created_by,created_at FROM spec_fragments WHERE project_id=? ORDER BY created_at DESC LIMIT ?");
	stmt.bind_all(pid, limit);
	stmt.for_each([&](const db::Row& r) {
		fragments.push_back({ r.optional_text(0), r.optional_text(1), r.optional_text(2), r.optional_text(3), pg_time(r.optional_text(4)) });
	});
	std::vector<VersionEventRow> versions;
	stmt = db.prepare("SELECT id,version,kind,created_at FROM spec_version_logs WHERE project_id=? ORDER BY revision DESC LIMIT ?");
	stmt.bind_all(pid, limit);
	stmt.for_each([&](const db::Row& r) {
		versions.push_back({ r.optional_text(0), r.optional_text(1), r.optional_text(2), text_time(r.optional_text(3)) });
	});
	std::vector<AuditEventRow> audits;
	std::string in;
	for (std::size_t i = 0; i < kActions.size(); ++i) in += i ? ",?" : "?";
	stmt = db.prepare("SELECT id,action,target_kind,target_id,actor_display_name,actor_user_id,created_at FROM audit_log WHERE project_id=? AND action IN ("
		+ in + ") ORDER BY created_at DESC LIMIT ?");
	int index = 1;
	stmt.bind_text(index++, pid);
	for (const AuditAction& a : kActions) stmt.bind_text(index++, std::string(a.action));
	stmt.bind_number(index, limit);
	stmt.for_each([&](const db::Row& r) {
		audits.push_back({ r.optional_text(0), r.optional_text(1), r.optional_text(2), r.optional_text(3), r.optional_text(4), r.optional_text(5),
			pg_time(r.optional_text(6)) });
	});
	return Reply(200, project_events_body(fragments, versions, audits, limit), { { "content-type", "application/json" } });
}

}

double parse_event_limit(const std::optional<std::string>& value) {
	if (!value) return 30;
	const double n = lapilli::js_math::js_to_number(*value);
	if (!lapilli::js_math::js_is_integer(n) || n < 1) throw AppError::bad_request("invalid_limit");
	return std::min(n, 100.0);
}

std::string project_events_body(const std::vector<FragmentEventRow>& fragments, const std::vector<VersionEventRow>& versions,
	const std::vector<AuditEventRow>& audits, double limit) {
	std::vector<Event> events;
	for (const auto& row : fragments) {
		const Text id = present(row.id);
		if (!row.created_at || !id) continue;
		const Text source = present(row.source);
		events.push_back(make_event("fragment:" + *id, "fragment", *row.created_at, "断片を追加", snippet_json(row.content),
			source ? source : present(row.created_by), std::pair{ std::string("fragment"), *id }));
	}
	for (const auto& row : versions) {
		const Text id = present(row.id);
		if (!row.created_at || !id) continue;
		const Text version = present(row.version);
		events.push_back(make_event("version:" + *id, "systematize", *row.created_at,
			row.kind == "reconstruction" ? "断片を体系化" : "仕様の版を記録", version ? json_text("v" + *version) : "null", std::nullopt, std::nullopt));
	}
	for (const auto& row : audits) {
		const auto mapped = std::find_if(kActions.begin(), kActions.end(), [&](const AuditAction& a) { return row.action && a.action == *row.action; });
		if (!row.created_at || mapped == kActions.end()) continue;
		const Text kind = present(row.target_kind), id = present(row.target_id), name = present(row.actor_display_name);
		events.push_back(make_event("audit:" + row.id.value_or("null"), mapped->kind, *row.created_at, mapped->title, "null",
			name ? name : present(row.actor_user_id),
			kind && id && known_target(*kind) ? std::optional(std::pair{ *kind, *id }) : std::nullopt));
	}
	//新しい順。同じ時刻なら id の大きい順
	std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
		return a.at != b.at ? a.at > b.at : lapilli::text::js_compare(a.id, b.id) > 0;
	});
	if (static_cast<double>(events.size()) > limit) events.resize(static_cast<std::size_t>(limit));
	std::string body = "{\"items\":[";
	for (std::size_t i = 0; i < events.size(); ++i) body += (i ? "," : "") + events[i].json;
	return body + "],\"limit\":" + lapilli::json::number_to_json(limit) + "}";
}

std::vector<portus::RouteDef> project_event_routes(const AppContext& app) {
	std::vector<portus::RouteDef> routes;
	routes.emplace_back("GET", "/api/projects/{pid}/events", [&app](RequestContext& ctx) { return list_events(app, ctx); });
	return routes;
}

}
