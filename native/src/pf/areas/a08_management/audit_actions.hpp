// Domain: management-events
#pragma once
//管理イベントにする操作の一覧 (server/src/lib/management-audit-actions.ts)。http/api.cpp の record_audit だけが使う
#include <optional>
#include <string_view>

namespace pf::management {

struct EventType {
	const char* entity;
	const char* operation;
};

//audit_log の操作名 → 通知の種別。通知しない操作は空
std::optional<EventType> management_audit_action(std::string_view action);

}
