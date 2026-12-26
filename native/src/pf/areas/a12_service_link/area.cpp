// Domain: service-link
//担当12: ほかのサービスからの読み取り。設定が無ければ何も開かない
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
void prepare(http::AppContext& app, Runtime&) { service_link::load_link_config(process_env, app.config.port); }

void start(Runtime& runtime, const http::AppContext& app) {
	auto config = service_link::load_link_config(process_env, app.config.port);
	if (!config) return;
	const auto link = std::make_shared<std::unique_ptr<service_link::ServiceLink>>();
	try {
		*link = std::make_unique<service_link::ServiceLink>(app, *std::move(config));
	} catch (const std::exception& e) {
		throw std::runtime_error("service link: " + std::string(e.what()));
	}
	std::printf("[service-link] listening. key %s\n", (*link)->key_sha256().c_str());
	std::fflush(stdout);
	runtime.on_stop([link] { link->reset(); });
}

}

Area service_link() { return { .name = "12-service-link", .prepare = prepare, .start = start }; }

}
