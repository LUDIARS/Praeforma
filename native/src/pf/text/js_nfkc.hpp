// Domain: native-server
#pragma once
//JS の String.prototype.normalize('NFKC') (V8/ICU) と同じ正規化。表は native/tools/gen-js-nfkc.mjs で Node から作る
#include <string>
#include <string_view>

namespace pf::text {

std::string js_nfkc(std::string_view utf8);

}
