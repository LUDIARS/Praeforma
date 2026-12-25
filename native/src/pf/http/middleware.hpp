// Domain: native-server
#pragma once
//index.ts の app.use('*', ...) を同じ順で写したもの: no-store → 個人用 Origin 検査 → CORS
#include <exception>
#include <optional>

#include "pf/config.hpp"
#include "pf/http/app_error.hpp"
#include "portus/http.hpp"

namespace pf::http {

//UI調整期間のキャッシュ無効化 (middleware/no-store.ts)
portus::Middleware no_store_responses();

//個人用モード: 許可外の Origin は 403 local_origin_rejected、Origin 無しの状態変更は 403 local_origin_required
portus::Middleware local_origin_guard(const AppConfig& config);

//hono/cors (origin は関数指定)。許可した Origin だけ Access-Control-Allow-Origin を返し、応答に Vary: Origin を足す。
//OPTIONS はここで 204 を返す
portus::Middleware local_cors(const AppConfig& config);

//DB が断った理由のうち、要求の値か、ほかの書き込みとの重なりが原因のもの (Node 版の lib/db-errors.ts と同じ表)
std::optional<AppError> database_refusal(const std::exception& e);

//app.onError: AppError は { error, detail? } とその status、DB が断ったものは database_refusal、それ以外は 500 internal_error (いちばん内側に置く)
portus::Middleware app_errors(portus::Logger log);

}
