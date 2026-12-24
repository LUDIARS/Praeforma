// Domain: native-server
#pragma once
#include <string_view>

namespace pf::text {

enum class Locale { en_US, ja };

//UTF-8 で受け、Node の localeCompare と同じ符号 (-1, 0, 1) を返す。ロケール省略時の呼び出し元は en_US を渡す。
int js_locale_compare(std::string_view a, std::string_view b, Locale locale);

}
