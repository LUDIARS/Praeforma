// Domain: management-events
#pragma once
//Cc 連携のルートと、run の状態の取り込み (server/src/routes/cc.ts、screen-flow.md §6)
#include <optional>
#include <string>
#include <vector>

#include "pf/areas/a08_management/cc_client.hpp"
#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::management {

//終わっていない run の状態を Cc から取り込む。pid が無ければ全プロジェクト。更新した件数を返す
//  1 件の失敗は警告だけで続ける。cancel が立ったら残りを見ずに戻る
int sync_cc_links(const http::AppContext& app, const CcOptions& options, const std::optional<std::string>& pid,
	const portus::FetchCancelFlag& cancel = nullptr);

std::vector<portus::RouteDef> cc_routes(const http::AppContext& app);

}
