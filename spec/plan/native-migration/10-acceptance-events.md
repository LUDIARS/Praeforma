# 10 受け入れの event・評価・終了、ブランチの写し

共通の決まりは [00-foundation.md](00-foundation.md)。実装は `native/src/pf/areas/a10_acceptance_events/`。

## JSON.parse の誤りの文言

`v8_json_error.hpp` の `pf::json::v8_json_error(text)` が、Node 22 (V8) の `JSON.parse` が投げる `message` を返す (読めれば空)。
受け入れの式の `bad_expression: …` のほか、Studio と会話の `llm_bad_json` の `detail.reason` にも使える (reason は `String(e)` なので `SyntaxError: ` を頭に付ける)。値は `json/js_parse.hpp` で読む。

- 文言は UTF-16 で返す。前後の切り取りと `Unexpected token '…'` の 1 文字は UTF-16 の単位なので、絵文字では対にならないサロゲートが残る。
  応答の本文には `utf16_to_json` (`\ud83d` の表記)、DB・ログには `utf16_to_utf8` (U+FFFD) を使うと Node 版と同じになる。
- 分かったこと: `"\` で終わる文字列だけは `Unterminated string` でなく `Unexpected end of JSON input`。`\u` の途中で終わると `Bad Unicode escape`。
  `\` の後ろが Latin-1 の外の文字 (`\敵`) のときは `Bad escaped character` でなく `Unexpected token '敵', …`。
- 期待値は `native/tools/gen-10-v8-json-error.mjs` で作る。決まった形 201 件と、正しい式を乱数で壊した 1200 件を ctest で比べる。
  手元では乱数を 90 万件に増やして Node 22.24 と一致した。
- V8 の文言は Node の版で変わる。Node を上げたら期待値を作り直して比べる。
