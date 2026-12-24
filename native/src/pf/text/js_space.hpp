// Domain: native-server
#pragma once
//JS の \s (と String.prototype.trim) が空白とみなす文字
#include <string>
#include <string_view>
#include <vector>

namespace pf::text {

bool is_js_space(char32_t c);

//text.split(/\s+/).filter(Boolean)
std::vector<std::string> js_split_whitespace(std::string_view utf8);

}
