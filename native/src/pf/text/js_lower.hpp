// Domain: native-server
#pragma once
//JS の String.prototype.toLowerCase (V8/ICU) と同じ小文字化。表は native/tools/gen-js-lower.mjs で Node から作る
#include <string>
#include <string_view>

namespace pf::text {

std::string js_to_lower(std::string_view utf8);

}
