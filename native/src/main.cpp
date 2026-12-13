//praeforma-native: Praeforma の C++ 版の起動口 (server/src/local.ts + index.ts の個人用 SQLite モード)
//  段0: /api/health と web/dist の配信。API の移植は spec/plan/native-migration.md の段に沿って足す
#include <csignal>
#include <cstdio>
#include <exception>

#include "pf/config.hpp"
#include "pf/db/local_sqlite.hpp"
#include "pf/http/app.hpp"
#include "pf/repo_root.hpp"
#include "pf/service_version.hpp"
#include "portus/http.hpp"
#include "portus/log.hpp"

namespace {
portus::EventLoop* g_loop = nullptr;
}

int main() {
	portus::Logger log = portus::logger_from_env("praeforma");
	portus::install_terminate_handler(log);

	pf::http::AppContext app;
	try {
		app.config = pf::load_config();
	} catch (const std::exception& e) {
		std::fprintf(stderr, "[praeforma] invalid configuration: %s\n", e.what());
		return 2;
	}
	if (const auto reason = pf::unsupported_reason(app.config)) {
		std::fprintf(stderr, "[praeforma] %s\n", reason->c_str());
		return 2;
	}
	app.repo_root = pf::resolve_repo_root();
	if (!app.repo_root) {
		std::fprintf(stderr, "[praeforma] repository root not found (set PRAEFORMA_REPO_ROOT)\n");
		return 2;
	}
	app.version = pf::resolve_service_version(pf::process_env, app.repo_root);
	//DB が使えなくても起動は続け、/api/health は db: "down" で返す
	app.db = pf::probe_local_sqlite(app.config.local_db_path);
	if (!app.db.ok) std::fprintf(stderr, "[db] local sqlite unavailable: %s\n", app.db.error.value_or("").c_str());

	portus::EventLoop loop;
	g_loop = &loop;
	std::signal(SIGINT, [](int) { g_loop->stop(); });
	std::signal(SIGTERM, [](int) { g_loop->stop(); });

	portus::HttpServerOptions options = pf::http::make_server_options(app);
	options.log = log.child("http");
	portus::HttpServer server(loop, std::move(options));
	int port = 0;
	try {
		//個人用モードは 127.0.0.1 だけで待つ
		port = server.listen(app.config.port, "127.0.0.1");
	} catch (const std::exception& e) {
		std::fprintf(stderr, "[praeforma] listen failed: %s\n", e.what());
		return 1;
	}
	std::printf("[praeforma] LOCAL MODE (sqlite + no auth) — native\n");
	std::printf("[praeforma] listening on http://localhost:%d\n", port);
	std::printf("[praeforma] db: %s\n", app.db.ok ? "sqlite" : "down");
	std::fflush(stdout);

	loop.run();
	server.close();
	log.flush();
	return 0;
}
