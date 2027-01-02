// Domain: screen-flow
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::conversations {

// 認可済み project の読取スナップショット。HTTP と MONAD 端から同じ保存処理を読む。
lapilli::Json read_conversation(db::Connection& db, const std::string& pid, const std::string& kind, const std::string& target_id);

///api/projects/:pid/conversations (server/src/routes/conversations.ts)
std::vector<portus::RouteDef> conversation_routes(const http::AppContext& app);
///api/projects/:pid/domain-proposals (server/src/routes/domain-proposals.ts)
std::vector<portus::RouteDef> domain_proposal_routes(const http::AppContext& app);

//writer の出力 → 検査済みの candidates。形が違う・資料に無い参照・登録済みの名前・重複があれば空 (502 invalid_domain_proposal)
std::optional<lapilli::Json> parse_candidates(const lapilli::Json& material, const std::string& output);

}
