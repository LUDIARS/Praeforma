// Domain: collaborative-editing
//担当02: WebSocket /ws/edit (server/src/ws/collab.ts)
#include <cstdio>

#include "pf/areas/a02_collab/collab.hpp"
#include "pf/areas/areas.hpp"

namespace pf::areas {

namespace {

//configure には Runtime が来ないので、prepare で受け取っておく (停止で手放す)
Runtime* g_runtime = nullptr;

void prepare(http::AppContext&, Runtime& runtime) {
	g_runtime = &runtime;
	runtime.on_stop([] { g_runtime = nullptr; });
}

//個人用モードでは受けない (index.ts の attachCollab の条件)
void configure(portus::HttpServerOptions& options, const http::AppContext& app) {
	if (app.config.local_mode || !g_runtime) return;
	options.websocket_upgrade = collab::make_upgrade(app, *g_runtime);
	std::printf("[collab] WebSocket attached at /ws/edit\n");
}

}

Area collab() { return { .name = "02-collab", .prepare = prepare, .configure = configure }; }

}
