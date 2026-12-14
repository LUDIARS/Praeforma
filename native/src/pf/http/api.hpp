#pragma once
//API ハンドラの共通部品: DB の接続を借りる、個人用モードの利用者、requireRole、pagination、JSON 応答
#include <string>
#include <string_view>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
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

//要求ごとに接続を借りる (返すのは Lease が消えるとき)。DB が使えなければ 500 db_unavailable
db::Pool::Lease open_db(const AppContext& app);

//requireRole: :pid のメンバーで、役割が allowed に入っていなければ 403 role_required。役割を返す
std::string require_role(db::Connection& db, const std::string& project_id, const std::vector<std::string>& allowed);

//全役割 (viewer 以上)
const std::vector<std::string>& all_roles();

//parsePagination (lib/pagination.ts)。limit / offset は JS の Number
struct Page {
	double limit = 50;
	double offset = 0;
};
Page parse_pagination(const portus::RequestContext& ctx);
//limit / offset を bind する (node-postgres と同じく String(n)。整数でなければ Postgres が拒む)
void bind_number(db::Statement& stmt, int index, double value);

//c.req.query(name)。無ければ空
std::string query_param(const portus::RequestContext& ctx, std::string_view name);
//c.req.param(name)
std::string path_param(const portus::RequestContext& ctx, std::string_view name);

}
