#pragma once
//LLM が返した JSON は型が保証されない。Node 版がそのまま JS の式と node-postgres に通していた値を、同じ結果にする部品
#include <optional>
#include <stdexcept>
#include <string>

#include "lapilli/json.hpp"

namespace pf::conversations {

//式の途中で投げられる TypeError。what() は String(error) と同じ ("TypeError: ...")
class JsTypeError : public std::runtime_error {
public:
	explicit JsTypeError(const std::string& expression) : std::runtime_error("TypeError: " + expression + " is not a function") {}
};

//object の value[key] (無い・object でない・null は nullptr。つまり ?? の左が通らないもの)
const lapilli::Json* present(const lapilli::Json& value, const char* key);
//JS の真偽 (nullptr は undefined)
bool truthy(const lapilli::Json* value);
//String(value)
std::string to_js_string(const lapilli::Json& value);
//node-postgres の prepareValue: 文字列・String(数)・配列は Postgres の配列の書き方・object は JSON.stringify・null は空
std::optional<std::string> pg_value(const lapilli::Json& value);
//(value ?? '').slice(0, end): 文字列と配列だけが slice を持つ。それ以外は JsTypeError(expression)
lapilli::Json slice_head(const lapilli::Json* value, long long end, const std::string& expression);
//Postgres の失敗 (db/pg の "postgres: ERROR:  本文\nDETAIL: ...") を String(error) と同じ "error: 本文" にする。ほかはそのまま
std::string error_string(const std::exception& e);
//error_string に unique か duplicate がある (/unique|duplicate/i)
bool is_unique_violation(const std::exception& e);
//text 列に渡す文字列。NUL は Postgres が拒む (libpq の文字列では途中で切れてしまうので、送る前に投げる)
const std::string& pg_text(const std::string& text);

}
