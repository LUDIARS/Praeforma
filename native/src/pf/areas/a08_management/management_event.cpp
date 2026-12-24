// Domain: management-events
#include "pf/areas/a08_management/management_event.hpp"

#include <algorithm>
#include <stdexcept>
#include <vector>

#include "lapilli/json.hpp"
#include "lapilli/text.hpp"
#include "lapilli/url.hpp"
#include "pf/db/rows.hpp"
#include "pf/net/outbound.hpp"
#include "portus/crypto.hpp"

namespace pf::management {

using lapilli::Json;

namespace {

std::string digest(std::string_view value) { return portus::hex(portus::sha256(value)); }

bool alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

//^[A-Za-z0-9][A-Za-z0-9._-]{0,max-1}$
bool plain_id(std::string_view text, std::size_t max) {
	return !text.empty() && text.size() <= max && alnum(text[0])
		&& std::all_of(text.begin(), text.end(), [](char c) { return alnum(c) || c == '.' || c == '_' || c == '-'; });
}

//利用者の文章を入れない定型文
std::string summary_of(const std::string& entity, const std::string& operation) {
	const int op = operation == "created" ? 0 : operation == "updated" ? 1 : operation == "deleted" ? 2 : -1;
	static const char* const spec[] = { "仕様を追加しました。", "仕様を更新しました。", "仕様を削除しました。" };
	static const char* const scene[] = { "シーンを追加しました。", "シーン設計を更新しました。", "シーンを削除しました。" };
	static const char* const domain[] = { "ドメインを追加しました。", "ドメイン定義または関連付けを更新しました。", "ドメインを削除しました。" };
	const auto* lines = entity == "spec" ? spec : entity == "scene" ? scene : entity == "domain" ? domain : nullptr;
	if (!lines || op < 0) throw std::invalid_argument("unknown management change");
	return lines[op];
}

//^127(\.\d{1,3}){3}$ (host は URL の解析で正準形になっている)
bool is_loopback(const std::string& host) {
	return host == "localhost" || host == "[::1]" || (host.starts_with("127.") && lapilli::url::parse_ipv4(host).has_value());
}

}

std::string ManagementEvent::to_json() const {
	return lapilli::json::stringify(Json{ { "event_key", event_key }, { "source", "pf" }, { "kind", kind }, { "project_code", project_code },
		{ "target_key", target_key }, { "origin", origin }, { "summary", summary }, { "observed_at", observed_at } });
}

std::optional<std::int64_t> parse_iso_ms(std::string_view text) {
	if (text.size() < 20 || text[10] != 'T' || text.back() != 'Z') return std::nullopt;
	//Postgres の timestamptz の文字列と同じ並びにして、同じ読み方を使う
	std::string as_pg(text.substr(0, text.size() - 1));
	as_pg[10] = ' ';
	const auto ms = db::v8_date_from_pg_timestamptz(as_pg + "+00");
	return ms ? std::optional(static_cast<std::int64_t>(*ms)) : std::nullopt;
}

ManagementEvent build_management_event(const events::ManagementChange& change, std::int64_t now_ms) {
	const auto observed = change.observed_at ? parse_iso_ms(*change.observed_at) : std::optional(now_ms);
	if (!observed || *observed < 0) throw std::invalid_argument("invalid_management_event_time");
	ManagementEvent event;
	event.event_key = "pf:" + change.entity + ":"
		+ digest(lapilli::json::stringify(Json::array({ change.project_id, change.target_id, change.change_id })));
	event.kind = change.entity + "-" + change.operation;
	event.project_code = plain_id(change.project_id, 64) ? change.project_id : "pf-" + digest(change.project_id).substr(0, 32);
	event.target_key = change.entity + "/" + (plain_id(change.target_id, 128) ? change.target_id : digest(change.target_id));
	event.origin = change.origin.value_or("human");
	event.summary = summary_of(change.entity, change.operation);
	event.observed_at = *observed;
	return event;
}

std::optional<std::string> resolve_management_events_url(const EnvLookup& env) {
	const auto trimmed = [&](const char* name) { return lapilli::text::js_trim(env(name).value_or("")); };
	const std::string explicit_url = trimmed("CONCORDIA_MANAGEMENT_EVENTS_URL");
	const std::string configured = explicit_url.empty() ? trimmed("CONCORDIA_URL") : explicit_url;
	if (configured.empty() || lapilli::text::ascii_lower(configured) == "off") return std::nullopt;
	const auto url = lapilli::url::parse(configured);
	if (!url || !(url->protocol == "https:" || (url->protocol == "http:" && is_loopback(url->hostname)))
		|| !url->username.empty() || !url->password.empty() || !url->hash.empty() || !url->search.empty()) {
		throw std::invalid_argument("invalid_management_events_url");	//値は出さない
	}
	return explicit_url.empty() ? url->origin() + "/v1/management/events" : url->href();
}

Delivery classify_management_event_status(int status) {
	if (status >= 200 && status < 300) return Delivery::delivered;
	if (status >= 400 && status < 500) return Delivery::refused;
	return Delivery::retry;
}

Delivery post_management_event(const std::string& url, const ManagementEvent& event, const portus::FetchCancelFlag& cancel) {
	net::Request request;
	request.method = "POST";
	request.headers = { { "content-type", "application/json" } };
	request.body = event.to_json();
	request.timeout_ms = 5000;
	request.ignore_body = true;	//結果は応答の頭だけで決める
	request.redirect = net::Redirect::manual;
	request.deadline = net::Deadline::abort_signal;
	request.cancel = cancel;
	try {
		return classify_management_event_status(net::request(url, request).status);
	} catch (const net::OutboundError&) {
		//時間切れや切断では、相手が受け取ったか分からない。同じ内容をもう一度送る (受け手は event_key で 1 件にする)
		return Delivery::retry;
	}
}

}
