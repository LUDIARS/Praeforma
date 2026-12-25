// Domain: native-server
#pragma once
//段3 以降のルートが共有する部品 (本文の検査、project の存在、役割、hono/body-limit)
#include <concepts>
#include <string>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/zod/zod.hpp"
#include "portus/http.hpp"

namespace pf::routes {

//c.req.json().catch(() => null) を schema で検査する。だめなら 400 code (detail は error.flatten())
lapilli::Json parse_body(const portus::RequestContext& ctx, const zod::Schema& schema, const std::string& code);

//data[key] (無ければ nullptr)
const lapilli::Json* field(const lapilli::Json& data, const char* key);

bool has_role(const std::vector<std::string>& roles, const std::string& role);

//後段の requireRole(allowed) を、前の requireRole で読んだ役割で判定する (403 role_required)
void require_edit(const std::string& role, const std::vector<std::string>& allowed);

//削除されていない project か (無ければ 404 project_not_found)
void require_live_project(db::Connection& db, const std::string& pid);

//table の id の行が pid の project の物か (削除した行も含む)
bool in_project(db::Connection& db, const std::string& table, const std::string& pid, const std::string& id);

//bodyLimit({ maxSize }): 超えたら HTTPException(413) を投げ、app.onError が AppError でないので 500 internal_error にする
void enforce_body_limit(const portus::RequestContext& ctx, std::size_t max_size);

//BEGIN … COMMIT。投げたら ROLLBACK して投げ直す (Drizzle の transaction と同じ)
template <class F>
	requires std::invocable<F&>
void in_transaction(db::Connection& db, F&& body) {
	db.exec("BEGIN");
	try {
		body();
		db.exec("COMMIT");
	} catch (...) {
		try {
			db.exec("ROLLBACK");
		} catch (...) {
		}
		throw;
	}
}

//差し替えが重なっても、後の方が前の方の行を見てから消すように、親の行を先に押さえる。in_transaction の中で使う
void lock_row(db::Connection& db, const std::string& table, const std::string& id);

//重なりがあるか
bool has_duplicate(std::vector<std::string> values);

}
