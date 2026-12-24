// Domain: screen-flow
#pragma once
//lib/conversation-prompt.ts と lib/llm.ts の extractJson・chatOnce の写し。DB も通信も知らない
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/anatomia/client.hpp"

namespace pf::conversations {

struct Target {
	std::string kind;	//project | domain | layout | object | transition
	std::string id;
	std::string name;
	std::optional<std::string> description;
	lapilli::Json to_json() const;
};

//linked = 正本が引けた / unlinked = 射影が無い / unconfigured = Anatomia 未設定 / unavailable = 取得失敗
enum class AnatomiaStatus { linked, unlinked, unconfigured, unavailable };

struct HistoryItem {
	bool user = true;
	std::string content;
};

struct PromptInput {
	const lapilli::Json& model;	//load_export_model
	const Target& target;
	AnatomiaStatus status = AnatomiaStatus::unconfigured;
	std::optional<anatomia::Domain> domain;
	std::vector<HistoryItem> history;	//全件。指示に入れるのは直近 20 件
	std::string user_message;
};
std::string build_prompt(const PromptInput& input);

//extractJson。取り出せない・読めないものは空 (呼び出し側はどちらも同じに扱う)
std::optional<lapilli::Json> extract_json(std::string_view text);

struct Reply {
	std::string content;
	lapilli::Json proposals = lapilli::Json::array();
};
//chatOnce + normalizeReply: JSON でない返答は文章として扱う
Reply parse_reply(const std::string& output);

}
