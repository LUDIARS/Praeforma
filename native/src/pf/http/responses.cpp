// Domain: native-server
#include "pf/http/responses.hpp"

namespace pf::http {

portus::Reply hono_json(const portus::Json& data, int status) {
	return portus::Reply(status, data.dump(), { { "content-type", "application/json" } });
}

portus::Reply hono_text(std::string body, int status) {
	return portus::Reply(status, std::move(body), { { "content-type", "text/plain; charset=UTF-8" } });
}

portus::Reply hono_html(std::string body, int status) {
	return portus::Reply(status, std::move(body), { { "content-type", "text/html; charset=UTF-8" } });
}

}
