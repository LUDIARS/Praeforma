#pragma once
//API ハンドラの共通部品: DB を開く、個人用モードの利用者、requireRole、pagination、JSON 応答
#include <string>
#include <string_view>
#include <vector>

#include "lapilli/json.hpp"
#include "lapilli/sqlite.hpp"
#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::http {

//個人用モードの固定ローカル利用者 (index.ts の enableLocalAuth)。個人データは持たない
struct Identity {
	std::string user_id;
	std::string role;
	std::string display_name;
};
const Identity& local_identity();

//JSON.stringify と同じ本文で、Hono の c.json と同じ Content-Type の応答
portus::Reply json_reply(const lapilli::Json& body, int status = 200);

//要求ごとに既存の SQLite を開く (1 接続 1 スレッド)。DB が使えなければ 500 db_unavailable
lapilli::sqlite::Database open_db(const AppContext& app);

//requireRole: :pid のメンバーで、役割が allowed に入っていなければ 403 role_required。役割を返す
std::string require_role(lapilli::sqlite::Database& db, const std::string& project_id, const std::vector<std::string>& allowed);

//全役割 (viewer 以上)
const std::vector<std::string>& all_roles();

//parsePagination (lib/pagination.ts)。limit / offset は JS の Number
struct Page {
	double limit = 50;
	double offset = 0;
};
Page parse_pagination(const portus::RequestContext& ctx);
//limit / offset を bind する (整数でなければ double のまま渡し、Node 版と同じく SQLite が拒む)
void bind_number(lapilli::sqlite::Statement& stmt, int index, double value);

//c.req.query(name)。無ければ空
std::string query_param(const portus::RequestContext& ctx, std::string_view name);
//c.req.param(name)
std::string path_param(const portus::RequestContext& ctx, std::string_view name);

}
