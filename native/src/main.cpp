// Domain: native-server
//praeforma-native: Praeforma の C++ 版の起動口 (server/src/index.ts、保存先は Postgres)
//  API の移植は spec/plan/native-migration.md の段に沿って足す
#include <csignal>
#include <cstdio>
#include <exception>
#include <memory>

#include "pf/areas/areas.hpp"
#include "pf/cli/cli.hpp"
#include "pf/config.hpp"
#include "pf/db/monitor.hpp"
#include "pf/db/pg.hpp"
#include "pf/git/activity.hpp"
#include "pf/http/app.hpp"
#include "pf/net/outbound.hpp"
#include "pf/repo_root.hpp"
#include "pf/runtime/runtime.hpp"
#include "pf/service_version.hpp"
#include "portus/http.hpp"
#include "portus/log.hpp"

namespace {
portus::EventLoop* g_loop = nullptr;
}

int main(int argc, char** argv) {
	//引数があれば一回限りのコマンド (migrate・db-init・snapshot)。無ければサーバ
	if (argc > 1) return pf::cli::run(pf::cli::utf8_args(argc, argv));

	portus::Logger log = portus::logger_from_env("praeforma");
	portus::install_terminate_handler(log);

	pf::http::AppContext app;
	app.log = log;
	try {
		app.config = pf::load_config();
		pf::net::validate_test_origin_map();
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
	//Node 版と同じく、リポジトリの置き場所を見るのは個人用モードだけ
	if (app.config.local_mode) app.git_activity = std::make_shared<pf::git::ProjectGitActivity>(pf::git::default_repos_root(pf::process_env, *app.repo_root));
	//DB が使えなくても起動は続け、/api/health は db: "down" で返す
	if (!app.config.database_url) {
		//既定の接続先へ黙って繋がない (Node 版の markDbUnavailable と同じ文言)
		app.db = { false, "PRAEFORMA_DATABASE_URL is required when PRAEFORMA_LOCAL_STORAGE=postgres" };
	} else {
		try {
			auto pool = std::make_shared<pf::db::Pool>(*app.config.database_url);
			pool->acquire()->exec("SELECT 1");
			app.pool = std::move(pool);
			app.db = { true, std::nullopt };
			app.db_monitor = std::make_shared<pf::db::Monitor>(*app.config.database_url);
		} catch (const std::exception& e) {
			app.db = { false, std::string(e.what()) };
		}
	}
	if (app.db.ok) std::printf("[db] connected\n");
	else std::fprintf(stderr, "[db] not connected: %s\n", app.db.error.value_or("").c_str());

	portus::EventLoop loop;
	g_loop = &loop;
	std::signal(SIGINT, [](int) { g_loop->stop(); });
	std::signal(SIGTERM, [](int) { g_loop->stop(); });

	pf::Runtime runtime(loop);
	try {
		for (const auto& area : pf::areas::all()) {
			if (area.prepare) area.prepare(app, runtime);
		}
	} catch (const std::exception& e) {
		std::fprintf(stderr, "[praeforma] invalid configuration: %s\n", e.what());
		return 2;
	}
	portus::HttpServerOptions options = pf::http::make_server_options(app, log.child("http"));
	portus::HttpServer server(loop, std::move(options));
	int port = 0;
	try {
		//個人用モードは 127.0.0.1 だけで待つ。複数人モードは Node の serve の既定 (全部の IPv6 と IPv4。IPv6 が無ければ IPv4 だけ)
		if (app.config.local_mode) {
			port = server.listen(app.config.port, "127.0.0.1");
		} else {
			try {
				port = server.listen(app.config.port, "::");
			} catch (const std::exception&) {
				port = server.listen(app.config.port, "0.0.0.0");
			}
		}
	} catch (const std::exception& e) {
		std::fprintf(stderr, "[praeforma] listen failed: %s\n", e.what());
		return 1;
	}
	if (app.config.local_mode) std::printf("[praeforma] LOCAL MODE (postgres + no auth) — native\n");
	std::printf("[praeforma] listening on http://localhost:%d\n", port);
	std::fflush(stdout);
	int result = 0;
	try {
		for (const auto& area : pf::areas::all()) {
			if (area.start) area.start(runtime, app);
		}
		loop.run();
	} catch (const std::exception& e) {
		std::fprintf(stderr, "[praeforma] start failed: %s\n", e.what());
		result = 1;
	}
	*pf::stop_flag() = true;	//外の応答や CLI を待っている要求を打ち切る (server.close はハンドラの終わりを待つ)
	server.close();
	runtime.stop();
	log.flush();
	return result;
}
