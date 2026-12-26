// Domain: management-events
//担当08: Cc 連携・管理イベント・最近の出来事 (server/src/routes/cc.ts、project-events.ts、lib/management-*.ts)
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>

#include "pf/areas/a08_management/cc_routes.hpp"
#include "pf/areas/a08_management/management_event.hpp"
#include "pf/areas/a08_management/management_queue.hpp"
#include "pf/areas/a08_management/project_events.hpp"
#include "pf/areas/areas.hpp"
#include "pf/events/management.hpp"

namespace pf::areas {

namespace {

using namespace std::chrono_literals;
using namespace pf::management;

void warn(const std::string& message) { std::fprintf(stderr, "[cc-management-events] %s\n", message.c_str()); }

//startManagementEvents。待ち受けを始める前に差し込み、最初の書き込みから送る
void start_management_events(http::AppContext&, Runtime& runtime) {
	std::optional<std::string> url;
	try {
		url = resolve_management_events_url();
	} catch (const std::invalid_argument&) {
		warn("invalid Concordia management events URL; delivery disabled");
		return;
	}
	if (!url) return;
	auto queue = std::make_shared<ManagementEventQueue>(ManagementEventQueue::Hooks{
		.send = [url = *url](const ManagementEvent& event, const portus::FetchCancelFlag& cancel) { return post_management_event(url, event, cancel); },
		.after = [&runtime](std::chrono::milliseconds delay, std::function<void()> task) {
			return runtime.after("cc-management-events", delay, std::move(task));
		},
		.warn = warn,
	});
	events::set_management_sink([queue](const events::ManagementChange& change) {
		const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		queue->enqueue(build_management_event(change, now));
	});
	runtime.on_stop([queue] {
		events::set_management_sink({});
		queue->close();
	});
}

std::vector<portus::RouteDef> routes(const http::AppContext& app) {
	std::vector<portus::RouteDef> out = cc_routes(app);
	for (auto& route : project_event_routes(app)) out.push_back(std::move(route));
	return out;
}

//Cc の run の状態の取り込み (30 秒ごと)。未設定なら始めない
void start_cc_sync(Runtime& runtime, const http::AppContext& app) {
	const CcOptions options = load_cc_options();
	if (!options.configured() && !app.concordia) return;
	const auto stopping = std::make_shared<std::atomic<bool>>(false);
	runtime.on_stop([stopping] { *stopping = true; });
	runtime.every("cc-sync", 30s, [&app, options, stopping] { sync_cc_links(app, options, std::nullopt, stopping); });
}

}

Area management() {
	return { .name = "08-management", .prepare = start_management_events, .routes = routes, .start = start_cc_sync };
}

}
