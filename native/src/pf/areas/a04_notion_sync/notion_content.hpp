// Domain: notion-sync
#pragma once
//lib/notion-publication-content.ts・notion-import-content.ts・notion-managed-blocks.ts: カードに書く内容と、カードから読む内容
#include <optional>
#include <string>
#include <vector>

#include "pf/areas/a04_notion_sync/notion_board.hpp"

namespace pf::notion {

struct Publication {
	std::string title;
	std::string source_url;
	std::string body;

	//JSON.stringify(publication)。送信待ちの表に入り、前に送ったものとの一致で送り直すかを決める (Node 版と 1 バイトも変えない)
	std::string payload() const;
};

//UTF-16 の長さ size ごとに切る。サロゲートの対は割らない
std::vector<std::string> split_text(const std::string& text, std::size_t size);
//rich_text の配列 (1000 文字ずつ)
Json notion_text(const std::string& text);
//team が空ならチームを変えない。tags は今のカードの「タグ」(無ければ nullptr)
Json page_properties(const Publication& publication, const std::optional<std::string>& team, const Json* tags);

struct Sprint {
	std::string id, project_id, title, goal;
	double total = 0, implemented = 0, unimplemented = 0, unverified = 0, reconstructed = 0, pending_not_implemented = 0;
};

//origin は PRAEFORMA_PUBLIC_URL の origin。spec は routes::read_planning_requirements の 1 件
Publication spec_publication(const std::string& origin, const std::string& project_id, const Json& spec);
Publication sprint_publication(const std::string& origin, const Sprint& sprint);

//new URL(url).origin。http(s) でない・読めなければ空
std::optional<std::string> url_origin(const std::string& url);
//isPfSource: Pf が公開したカードの出典か
bool is_pf_source(const std::string& source, const std::string& origin);

//カードの題名と本文の文字
std::string read_fragment_content(Board& board, const Json& page);
//Pf 管理のコードブロックを content に合わせる。人が書いたブロックは触らない
void write_requirements(Board& board, const std::string& page_id, const std::string& entity_id, const std::string& content);

}
