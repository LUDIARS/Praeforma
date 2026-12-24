// Domain: concept-sheet
#pragma once
//shared/concept-sheet-html.ts のうち server が使うもの: 保存してよい HTML かの検査と、文言が紙面に載っているかの確認
//  (finalizeConceptSheetHtml は web だけが使うので移さない)
//  正規表現は i フラグだけで u フラグが無いので、大小の同一視は ASCII だけ。\s は JS の空白、\b は ASCII の語
#include <cstddef>
#include <string>
#include <vector>

namespace pf::concept_sheets {

constexpr std::size_t kHtmlMaxBytes = 300'000;

//designHtmlIssues: 問題の一覧 (重複なし、空なら可)
std::vector<std::string> design_html_issues(const std::string& html, std::size_t image_count);
//sheetShowsText: 空白の入れ方の違いだけを許して、紙面の文字に text が含まれるか
bool sheet_shows_text(const std::string& html, const std::string& text);

}
