// Domain: native-server
#pragma once
//Hono の c.json / c.text / c.html と同じ Content-Type の応答
#include <string>

#include "portus/http.hpp"

namespace pf::http {

portus::Reply hono_json(const portus::Json& data, int status = 200);
portus::Reply hono_text(std::string body, int status = 200);
portus::Reply hono_html(std::string body, int status = 200);

}
