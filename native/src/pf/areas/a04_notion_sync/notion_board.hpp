// Domain: notion-sync
#pragma once
//lib/notion-board.ts: 1 つのデータソースへの読み書き
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "pf/areas/a04_notion_sync/notion_http.hpp"

namespace pf::notion {

//notionId: 32 桁・ハイフンつきの UUID を小文字のハイフンつきにする。形が違えば RequestError (uncertain)
std::string notion_id(std::string_view value);
//同じ。文字列でなければ TypeError に当たる std::runtime_error
std::string notion_id(const Json* value);

struct SettingsInput {
	std::string data_source_id;
	std::string team;
	bool auto_sync = false;
};
//notionSettingsInput.safeParse。通らなければ空
std::optional<SettingsInput> parse_settings(const Json* body);

//rich_text の配列の文字
std::string plain_text(const Json* texts);

//new URLSearchParams(params).toString() の 1 つの値
std::string form_encode(std::string_view text);

class Board {
public:
	Board(Http& http, std::string id, portus::FetchCancelFlag cancel) : http_(http), id_(std::move(id)), cancel_(std::move(cancel)) {}

	std::vector<Json> team_pages(const std::string& team);
	std::vector<std::string> find_by_source(const std::string& url);
	Json page(const std::string& page_id);
	std::string create(const Json& properties);
	void update(const std::string& page_id, const Json& properties);
	std::vector<Json> blocks(const std::string& parent_id);
	void append(const std::string& parent_id, const Json& children);
	void update_block(const std::string& block_id, const Json& body);
	void archive_block(const std::string& block_id);
	std::vector<std::string> comments(const std::string& page_id);
	void comment(const std::string& page_id, const Json& rich_text);

private:
	Json send(const std::string& method, const std::string& path, const std::optional<Json>& body = std::nullopt) {
		return http_.request(method, path, body, cancel_);
	}
	//ページ送り。cursor が空でなければその続きを読む
	std::vector<Json> list(const std::function<Json(const std::string& cursor)>& load);
	std::vector<Json> list_path(const std::string& path, const std::string& params = "");
	std::vector<Json> query(const Json& filter);

	Http& http_;
	std::string id_;
	portus::FetchCancelFlag cancel_;
};

}
