// Domain: live-review
#pragma once
//shared/live-review.ts のサーバーが作る文: 題名と断片の本文 (§8.3、§17.4)。入力は検査を通した提出 (zod の出力)
#include <cstddef>
#include <string>

#include "lapilli/json.hpp"
#include "pf/live_review/schema.hpp"

namespace pf::live_review {

// 既存台帳から読んだ配置指摘と既存の結び付き判断を、画面用の読取値にする。書込・認可・通信なし。
lapilli::Json revision_moves_view(const lapilli::Json& task, const lapilli::Json& payload, const lapilli::Json& links, bool can_apply);

//revisionTaskSubject: 最初のショットのシーン名 (trim)、無ければアプリ名
std::string subject(const lapilli::Json& submission);
//revisionTaskTitle: 「<subject>」への指摘 N 件
std::string title(const lapilli::Json& submission);
//annotationLine: "N. [種類: 対象] 注釈" を 300 文字 (code point) で切る
std::string annotation_line(const lapilli::Json& item, std::size_t index);
//revisionTaskFragmentContent: 見出し・指摘の行・タスクの ID。limit (UTF-16) を超えたら後ろの指摘を「ほか N 件」にする
std::string fragment_content(const lapilli::Json& submission, const std::string& task_id, std::size_t limit = limits::fragment_chars);

}
