// Domain: native-server
#pragma once
//migration の SQL を 1 文ずつに割る (server/src/lib/sql-statements.ts)
#include <string>
#include <string_view>
#include <vector>

namespace pf::cli {

//行頭の空行と行コメントだけを剥がす。SQL の本体が残らなければ空
std::string strip_leading_comments(std::string_view chunk);

//行末の ; で割り、コメントだけの断片を除く。
//文字列・引用識別子・ドル引用・コメントの中の ; では割らない (plpgsql の関数本体や DO ブロックを途中で切らない)
std::vector<std::string> split_sql_statements(std::string_view sql);

}
