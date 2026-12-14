//praeforma-native: Praeforma の C++ 版の起動口 (server/src/local.ts + index.ts の個人用モード、保存先は Postgres)
//  API の移植は spec/plan/native-migration.md の段に沿って足す
#include <csignal>
#include <cstdio>
#include <exception>
#include <memory>

#include "pf/config.hpp"
#include "pf/db/pg.hpp"
#include "pf/git/activity.hpp"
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
	//個人用モードなので、Node 版と同じくリポジトリの置き場所を見る
	app.git_activity = std::make_shared<pf::git::ProjectGitActivity>(pf::git::default_repos_root(pf::process_env, *app.repo_root));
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

	portus::HttpServerOptions options = pf::http::make_server_options(app, log.child("http"));
	portus::HttpServer server(loop, std::move(options));
	int port = 0;
	try {
		//個人用モードは 127.0.0.1 だけで待つ
		port = server.listen(app.config.port, "127.0.0.1");
	} catch (const std::exception& e) {
		std::fprintf(stderr, "[praeforma] listen failed: %s\n", e.what());
		return 1;
	}
	std::printf("[praeforma] LOCAL MODE (postgres + no auth) — native\n");
	std::printf("[praeforma] listening on http://localhost:%d\n", port);
	std::fflush(stdout);

	loop.run();
	server.close();
	log.flush();
	return 0;
}
