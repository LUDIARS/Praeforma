// Domain: service-link
//担当12: サービス間の接続 (ほかのサービスからの読み取りと書き込み、Concordia への委託)。設定が無ければ何も開かない
#include <cstdio>
#include <memory>
#include <optional>
#include <stdexcept>

#include "pf/areas/a12_service_link/link.hpp"
#include "pf/areas/a12_service_link/link_config.hpp"
#include "pf/areas/areas.hpp"

namespace pf::areas {

namespace {

//設定の誤りは、待ち受ける前に見つける (main が invalid configuration で止める)
void prepare(http::AppContext& app, Runtime&) {
	const auto config = service_link::load_link_config(process_env, app.config.port, app.config.local_mode);
	//口を作る前に置く。つながるのは start の後
	if (config && config->concordia) app.concordia = std::make_shared<net::ServiceCalls>();
}

void start(Runtime& runtime, const http::AppContext& app) {
	auto config = service_link::load_link_config(process_env, app.config.port, app.config.local_mode);
	if (!config) return;
	std::shared_ptr<service_link::ServiceLink> link;
	try {
		link = std::make_shared<service_link::ServiceLink>(app, *std::move(config));
	} catch (const std::exception& e) {
		throw std::runtime_error("service link: " + std::string(e.what()));
	}
	std::printf("[service-link] listening. key %s\n", link->key_sha256().c_str());
	std::fflush(stdout);
	const auto concordia = app.concordia;
	if (concordia) concordia->open([link](const net::ServiceRequest& request) { return link->call(request); });
	runtime.on_stop([link, concordia] {
		if (concordia) concordia->close();
		link->stop();
	});
}

}

Area service_link() { return { .name = "12-service-link", .prepare = prepare, .start = start }; }

}
