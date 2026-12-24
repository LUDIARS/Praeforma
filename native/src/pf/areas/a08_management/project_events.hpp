// Domain: management-events
#pragma once
//ダッシュボードの「最近の出来事」 (server/src/lib/project-events.ts・routes/project-events.ts、spec/feature/project-dashboard.md)
//  断片の登録・仕様の版・操作記録を、その都度読んで時刻順に 1 本へまとめる。保存はしない
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::management {

using Text = std::optional<std::string>;	//DB の値 (NULL は空)

struct FragmentEventRow {
	Text id, content, source, created_by;
	std::optional<std::int64_t> created_at;	//epoch ms。読めない時刻は空
};
struct VersionEventRow {
	Text id, version, kind;
	std::optional<std::int64_t> created_at;
};
struct AuditEventRow {
	Text id, action, target_kind, target_id, actor_display_name, actor_user_id;
	std::optional<std::int64_t> created_at;
};

//?limit。既定 30、上限 100、1 未満と整数でないものは 400 invalid_limit
double parse_event_limit(const std::optional<std::string>& value);

//{"items":[…],"limit":n} の本文。80 文字で切った断片の末尾に半分だけ残ったサロゲートは、
//JSON.stringify と同じく \udXXX で出す (UTF-8 の文字列では持てないので、本文を直接組み立てる)
std::string project_events_body(const std::vector<FragmentEventRow>& fragments, const std::vector<VersionEventRow>& versions,
	const std::vector<AuditEventRow>& audits, double limit);

std::vector<portus::RouteDef> project_event_routes(const http::AppContext& app);

}
