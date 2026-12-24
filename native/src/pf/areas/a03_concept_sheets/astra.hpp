// Domain: concept-sheet
#pragma once
//Astra 役割で Codex CLI を 1 回呼ぶ (lib/astra-cli.ts)。読み取り専用の sandbox で、一時フォルダを作業場所にする
#include <atomic>
#include <string>

#include "pf/areas/a03_concept_sheets/writer.hpp"
#include "pf/config.hpp"

namespace pf::concept_sheets {

//PRAEFORMA_CODEX_BIN、無ければ標準の導入先 (%LOCALAPPDATA%)、それも無ければ PATH の codex
std::string resolve_codex_bin(const EnvLookup& env = process_env);

//一時フォルダは成功・失敗・時間切れ・打ち切りのどれでも消す。cancel が真になったら子を止めて Cancelled を投げる
//  astra_unavailable 503 / astra_timeout 504 / astra_failed 502 / astra_no_output 502
AstraResponse run_astra(const std::string& bin, const AstraRequest& request, const std::atomic<bool>* cancel);

}
