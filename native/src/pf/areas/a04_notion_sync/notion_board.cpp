// Domain: notion-sync
#include "pf/areas/a04_notion_sync/notion_board.hpp"

#include <set>

#include "lapilli/text.hpp"
#include "pf/areas/a04_notion_sync/js_value.hpp"
#include "pf/zod/zod.hpp"

namespace pf::notion {

namespace {

std::optional<std::string> normalized_id(std::string_view value) {
	std::string hex;
	const bool dashed = value.size() == 36;
	if (!dashed && value.size() != 32) return std::nullopt;
	for (std::size_t i = 0; i < value.size(); ++i) {
		if (dashed && (i == 8 || i == 13 || i == 18 || i == 23)) {
			if (value[i] != '-') return std::nullopt;
			continue;
		}
		const char c = value[i] >= 'A' && value[i] <= 'Z' ? static_cast<char>(value[i] - 'A' + 'a') : value[i];
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return std::nullopt;
		hex += c;
	}
	return hex.substr(0, 8) + "-" + hex.substr(8, 4) + "-" + hex.substr(12, 4) + "-" + hex.substr(16, 4) + "-" + hex.substr(20);
}

std::optional<std::string> data_source_id(std::string_view value) {
	constexpr std::string_view prefix = "collection://";
	return normalized_id(value.starts_with(prefix) ? value.substr(prefix.size()) : value);
}

Json single(const char* key, Json value) {
	Json out = Json::object();
	out[key] = std::move(value);
	return out;
}

}

std::string notion_id(std::string_view value) {
	auto id = normalized_id(value);
	if (!id) throw RequestError::uncertain();
	return *id;
}

std::string notion_id(const Json* value) {
	const auto id = js::text(value);
	if (!id) throw std::runtime_error("id is not a string");
	return notion_id(std::string_view(*id));
}

std::optional<SettingsInput> parse_settings(const Json* body) {
	using namespace zod;
	static const auto schema = object({
		{ "dataSourceId", string()->trim()->regex([](const std::string& v) { return data_source_id(v).has_value(); }) },
		{ "team", string()->trim()->min(1)->max(100) },
		{ "autoSync", boolean() },
	})->strict();
	const Result result = safe_parse(*schema, body);
	if (!result.success()) return std::nullopt;
	return SettingsInput{ *data_source_id(result.data->at("dataSourceId").get<std::string>()), result.data->at("team").get<std::string>(),
		result.data->at("autoSync").get<bool>() };
}

std::string plain_text(const Json* texts) {
	std::string out;
	for (const Json& item : js::array(texts)) {
		const Json* value = js::get(&item, "plain_text");
		if (js::nullish(value)) value = js::opt(js::get(&item, "text"), "content");
		out += js::joined(value);
	}
	return out;
}

std::string form_encode(std::string_view text) {
	static constexpr char hex[] = "0123456789ABCDEF";
	std::string out;
	for (const unsigned char c : text) {
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '*' || c == '-' || c == '.' || c == '_') out += static_cast<char>(c);
		else if (c == ' ') out += '+';
		else {
			out += '%';
			out += hex[c >> 4];
			out += hex[c & 15];
		}
	}
	return out;
}

std::vector<Json> Board::list(const std::function<Json(const std::string&)>& load) {
	std::vector<Json> items;
	std::set<std::string> seen;
	std::string cursor;
	for (;;) {
		Json page = load(cursor);
		const Json* results = js::get(&page, "results");
		const Json* has_more = js::get(&page, "has_more");
		if (!results || !results->is_array() || !has_more || !has_more->is_boolean()) throw RequestError::uncertain();
		for (Json& item : page["results"]) items.push_back(std::move(item));
		if (!has_more->get<bool>()) return items;
		cursor = js::text(js::get(&page, "next_cursor")).value_or("");
		//空・同じ続きが返ったら終わらないので止める
		if (cursor.empty() || !seen.insert(cursor).second) throw RequestError::uncertain();
	}
}

std::vector<Json> Board::list_path(const std::string& path, const std::string& params) {
	return list([&](const std::string& cursor) {
		return send("GET", path + "?" + params + "page_size=100" + (cursor.empty() ? "" : "&start_cursor=" + form_encode(cursor)));
	});
}

std::vector<Json> Board::query(const Json& filter) {
	return list([&](const std::string& cursor) {
		Json body = Json::object();
		body["filter"] = filter;
		body["page_size"] = 100;
		if (!cursor.empty()) body["start_cursor"] = cursor;
		return send("POST", "/data_sources/" + notion_id(id_) + "/query", body);
	});
}

std::vector<Json> Board::team_pages(const std::string& team) {
	Json filter = single("property", "チーム");
	filter["select"] = single("equals", team);
	std::vector<Json> out;
	for (Json& page : query(filter)) {
		if (js::truthy(js::get(&page, "in_trash")) || js::truthy(js::get(&page, "archived"))) continue;
		if (js::equals(js::opt(js::opt(js::get(js::get(&page, "properties"), "チーム"), "select"), "name"), team)) out.push_back(std::move(page));
	}
	return out;
}

std::vector<std::string> Board::find_by_source(const std::string& url) {
	Json filter = single("property", "出典");
	filter["url"] = single("equals", url);
	std::vector<std::string> out;
	std::vector<const Json*> matched;
	const auto rows = query(filter);
	for (const Json& page : rows)
		if (js::equals(js::opt(js::get(js::get(&page, "properties"), "出典"), "url"), url)) matched.push_back(&page);
	for (const Json* page : matched) out.push_back(notion_id(js::get(page, "id")));
	return out;
}

Json Board::page(const std::string& page_id) { return send("GET", "/pages/" + notion_id(page_id)); }

std::string Board::create(const Json& properties) {
	Json body = Json::object();
	body["parent"] = single("type", "data_source_id");
	body["parent"]["data_source_id"] = notion_id(id_);
	body["properties"] = properties;
	const Json page = send("POST", "/pages", body);
	const Json* id = js::get(&page, "id");
	//page.id ?? ''
	return js::nullish(id) ? notion_id(std::string_view()) : notion_id(id);
}

void Board::update(const std::string& page_id, const Json& properties) {
	send("PATCH", "/pages/" + notion_id(page_id), single("properties", properties));
}

std::vector<Json> Board::blocks(const std::string& parent_id) { return list_path("/blocks/" + notion_id(parent_id) + "/children"); }

void Board::append(const std::string& parent_id, const Json& children) {
	send("PATCH", "/blocks/" + notion_id(parent_id) + "/children", single("children", children));
}

void Board::update_block(const std::string& block_id, const Json& body) { send("PATCH", "/blocks/" + notion_id(block_id), body); }

void Board::archive_block(const std::string& block_id) { send("DELETE", "/blocks/" + notion_id(block_id)); }

std::vector<std::string> Board::comments(const std::string& page_id) {
	std::vector<std::string> out;
	for (const Json& comment : list_path("/comments", "block_id=" + notion_id(page_id) + "&")) out.push_back(plain_text(js::get(&comment, "rich_text")));
	return out;
}

void Board::comment(const std::string& page_id, const Json& rich_text) {
	Json body = Json::object();
	body["parent"] = single("page_id", notion_id(page_id));
	body["rich_text"] = rich_text;
	send("POST", "/comments", body);
}

}
