#include "pf/routes/review_overlay.hpp"
#include "pf/config.hpp"
#include "pf/http/api.hpp"
#include "pf/zod/zod.hpp"
#include "portus/net.hpp"
#include <algorithm>

namespace pf::routes {
using lapilli::Json;

std::string uri_component(std::string_view s) {
	static constexpr char hex[] = "0123456789ABCDEF";
	std::string out;
	for (unsigned char c : s) {
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
			std::string_view("-_.!~*'()").find(c) != std::string_view::npos)
			out += char(c);
		else {
			out += '%';
			out += hex[c >> 4];
			out += hex[c & 15];
		}
	}
	return out;
}

Json actio_implementation(const std::string& pid, const std::string& team, const Json& specs, const Json& scenarios) {
	using namespace zod;
	const auto unavailable = [](const std::string& msg) {
		return Json{{"state", "unavailable"}, {"message", msg}, {"items", Json::array()}};
	};
	auto base = process_env("PRAEFORMA_ACTIO_URL").value_or("");
	const auto client = process_env("PRAEFORMA_ACTIO_CLIENT_ID").value_or("");
	const auto secret = process_env("PRAEFORMA_ACTIO_CLIENT_SECRET").value_or("");
	if (base.empty() || client.empty() || secret.empty())
		return unavailable("Actio 連携未設定（PRAEFORMA_ACTIO_URL / CLIENT_ID / CLIENT_SECRET）");
	const auto failed = unavailable("Actio の実装状況を確認できません。接続設定・応答を確認してください。");
	if ((!base.starts_with("https://") && !base.starts_with("http://")) ||
		base.find_first_of("?#\r\n\\") != std::string::npos)
		return failed;
	const auto host = base.find("://") + 3;
	if (base.find('@', host) < base.find('/', host))
		return failed;
	if (base.ends_with('/'))
		base.pop_back();
	try {
		portus::FetchRequest req;
		req.timeout_ms = 15000;
		req.headers = {
			{"X-API-Client-ID", client}, {"X-API-Client-Secret", secret}, {"X-Decided-By", http::local_identity().user_id}};
		const auto res = portus::fetch(base + "/api/teams/" + uri_component(team) + "/planning/praeforma/projects/" +
										   uri_component(pid) + "/implementation/service",
									   req);
		if (!res.ok())
			return unavailable("Actio の実装状況を取得できません（HTTP " + std::to_string(res.status) +
							   "）。接続・チーム権限を確認してください。");
		const auto task = object({{"id", string()}, {"title", string()}, {"status", string()}, {"isBacklog", boolean()}});
		const auto confirmation = object({{"actorId", string()}, {"confirmedAt", string()}, {"note", string()}});
		const auto review = object({{"kind", enum_({"spec", "scenario"})},
									{"id", string()},
									{"title", string()},
									{"specificationRevision", string()},
									{"state", enum_({"unregistered", "in_progress", "returned", "specification_changed",
													 "awaiting_confirmation", "completed"})},
									{"tasks", array(task)},
									{"confirmation", nullable(confirmation)}});
		const auto schema = object({{"projectId", literal(pid)}, {"items", array(review)}});
		const auto data = lapilli::json::parse(res.body);
		const auto parsed = safe_parse(*schema, &data);
		if (!parsed.success())
			return failed;
		auto items = Json::array();
		for (const auto& item : parsed.data->at("items")) {
			const auto& allowed = item.at("kind") == "spec" ? specs : scenarios;
			if (std::any_of(allowed.begin(), allowed.end(), [&](const auto& row) { return row.at("id") == item.at("id"); }))
				items.push_back(item);
		}
		return Json{
			{"state", "available"}, {"message", "Actio のタスク／バックログと人間確認に基づく実装状況"}, {"items", items}};
	} catch (const std::exception&) {
		return failed;
	}
}
} // namespace pf::routes
