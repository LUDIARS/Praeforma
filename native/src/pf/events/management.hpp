// Domain: management-events
#pragma once
//Concordia への管理イベント (server/src/lib/management-events.ts) の発火点と送信側の間の口
//  保存した側は publish を呼ぶだけで、送信 (待ち行列・再試行・URL の検査) は areas/a08_management が受け持つ
//  送り先が設定されていなければ受け口は無く、何も送らない。転送する構成では、書き込みを処理した側 (C++、繋がらなければ Node) だけが送る
#include <functional>
#include <optional>
#include <string>

namespace pf::events {

//ManagementChange (management-event-payload.ts)
struct ManagementChange {
	std::string entity;
	std::string operation;
	std::string project_id;
	std::string target_id;
	std::string change_id;
	std::optional<std::string> observed_at = std::nullopt;	//ISO 8601。無ければ送信側が今の時刻を入れる
	std::optional<std::string> origin = std::nullopt;	//human | ai | system。無ければ送信側が human にする
};

using ManagementSink = std::function<void(const ManagementChange&)>;

//送信側を差し込む (空を渡すと外す)。起動時と停止時にだけ呼ぶ
void set_management_sink(ManagementSink sink);
bool management_enabled();	//isManagementEventsEnabled()
//保存の後に呼ぶ。送信側の失敗は呼び出し元へ投げない
void publish_management_change(const ManagementChange& change);

}
