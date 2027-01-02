// Domain: declared-frontend
#pragma once
//Pf の画面 (/ui) の配信物。外枠・レンダラ・宣言は ui/ のファイルのまま配り、値を埋め込まない
#include <filesystem>
#include <string>

#include "lapilli/json.hpp"
#include "portus/http.hpp"

namespace pf::frontend {

//ui/screens の宣言を、レンダラへ渡す 1 つの並びにする
lapilli::Json declarations(const std::filesystem::path& ui);
//name は /ui/ より後 (空なら外枠)
portus::Reply serve_ui(const std::filesystem::path& ui, const std::string& name);

}
