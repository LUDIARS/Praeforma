// Domain: collaborative-editing
#pragma once
//同じ project を編集している人どうしの WebSocket (server/src/ws/collab.ts の attachCollab)
#include <chrono>
#include <cstddef>

#include "pf/http/app.hpp"
#include "pf/runtime/runtime.hpp"
#include "portus/http_websocket.hpp"

namespace pf::collab {

struct Options {
	std::chrono::milliseconds ping_interval{ 30'000 };
	//1 接続で処理を待つメッセージの合計の上限。超えたら切る (Node 版には上限が無い)
	std::size_t max_queued = 256u * 1024 * 1024;
};

//HttpServerOptions::websocket_upgrade に入れる値。app と runtime はサーバより長く生かす。runtime を止めた後は何もしない
portus::WebSocketUpgradeOptions make_upgrade(const http::AppContext& app, Runtime& runtime, Options options = {});

}
