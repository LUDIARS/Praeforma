# 10 受け入れの event・評価・終了、ブランチの写し

共通の決まりは [00-foundation.md](00-foundation.md)。実装は `native/src/pf/areas/a10_acceptance_events/`。

## 移した経路

| 経路 | 実装 |
|---|---|
| `POST /acceptance/runs/:rid/events`・`/evaluate-events`・`/finish` | `acceptance_events.cpp`・`event_buffer.cpp` |
| `GET /branch-snapshot`・`GET /branch-snapshot/branches`・`PUT /branch-snapshot/binding` | `branch_snapshot.cpp`・`snapshot_files.cpp`・`snapshot_git.cpp` |

転送の表は `server/src/lib/native-routes/10-acceptance-events.ts`。背景処理は無い。

## 受け入れの event

- event は受けたプロセスのメモリに run ごと 5000 件まで貯まる。3 本を分けて転送すると評価が空の置き場を見るので、必ず一緒に転送する。
  構成を切り替えたとき・プロセスを起動し直したときに、終わっていない run の event は消える (Node 版の再起動と同じ)。
- `payload` は評価にも応答にも出ないので、C++ は検査だけして持たない。
- 式は、想定した 3 種類の形でない JSON でも Node 版 (JS の読み方) と同じ結果にする:
  - `null`・数・文字列・真偽値の式は `'sequence' in pattern` が例外になり、500 `internal_error`。前に保存した結果は残る。
  - 配列と、知らないキーだけの object は `unknown_pattern_kind`。
  - `sequence` が文字列・object でも添字と `length` で読む。`within_ms`・`ge`・`le` は JS の数への変換 (`null` は 0、`"500"` は 500)、`eq` は `===`。
  - 対象が `null` の式は、event が 1 件でもあれば例外、無ければ不合格。
- `observed` の無いキーは消え、`null` は残る。飛ばした条件 (無効・式が空) の応答には `error_message` のキーが無い。
- 無い run の `evaluate-events` は 500、`finish` は監査ログを残してから 404。

## ブランチの写し

- git は `lapilli::process` で引数の配列のまま起動する (シェルは通さない、1 回 30 秒・64 MiB まで)。起動できない・時間切れ・大きすぎる・0 以外の終了は、どれも同じ失敗。
  一覧が取れなければ 500 `git_failed:…`、1 つのファイルが読めないだけならそのファイルが無いのと同じ。
- 枝ごと・ファイルごとに順に起動する。枝が多いと 30 秒を超えうるので、転送の打ち切りは 5 分にした。git を待つ間は DB の接続を返しておく。
- 日本語名のファイルは git が引用符付きで出すので読めず、比べる対象にならない (Node 版と同じ)。1 つの枝で読むのは名前の順に 64 件まで。
- 先頭に BOM のある manifest は `JSON.parse` が読まないので「写しが読めない」になる。

## JSON.parse の誤りの文言

`json/v8_json_error.hpp` の `pf::json::v8_json_error(text)` が、Node 22 (V8) の `JSON.parse` が投げる `message` を返す (読めれば空)。
受け入れの式の `bad_expression: …` のほか、Studio と会話の `llm_bad_json` の `detail.reason` にも使える (reason は `String(e)` なので `SyntaxError: ` を頭に付ける)。値は `json/js_parse.hpp` で読む。

- 文言は UTF-16 で返す。前後の切り取りと `Unexpected token '…'` の 1 文字は UTF-16 の単位なので、絵文字では対にならないサロゲートが残る。
  応答の本文には `utf16_to_json` (`\ud83d` の表記)、DB・ログには `utf16_to_utf8` (U+FFFD) を使うと Node 版と同じになる。
- 分かったこと: `"\` で終わる文字列だけは `Unterminated string` でなく `Unexpected end of JSON input`。`\u` の途中で終わると `Bad Unicode escape`。
  `\` の後ろが Latin-1 の外の文字 (`\敵`) のときは `Bad escaped character` でなく `Unexpected token '敵', …`。
- 期待値は `native/tools/gen-v8-json-error.mjs` で作る。決まった形 201 件と、正しい式を乱数で壊した 1200 件を ctest で比べる。
  手元では乱数を 90 万件に増やして Node 22.24 と一致した。
- V8 の文言は Node の版で変わる。Node を上げたら期待値を作り直して比べる。

## 検査

- `native/tests/areas/10_acceptance_events_tests.cpp` — 5 通りの event の列 × 式の全組み合わせ、5000 件の上限、写しの中身と比較、枝の一覧。期待値は `native/tools/gen-10-acceptance-events.mjs`
- `native/tests/parity/suites/10-acceptance-events.mjs` — 受け入れと写しを、個人用モード (直・転送) と複数人モード (直) で。写しは使い捨ての git リポジトリ (日本語と空白のあるパス、65 本の枝)

## 残した差

どれも Node から転送する構成の普段の使い方では起きない。

- 4096 段 (`json/js_parse` の上限) を超える入れ子の式は 500 (Node 版は評価する)。
- 式・manifest の文字列に対にならないサロゲートのエスケープ (`"\ud800"`) があると、C++ は U+FFFD として読む。
- `/branch-snapshot/` の下の表に無いパスは、Node 版ではメンバーでない人に 403、C++ に直接つなぐと表に無いパスの応答 (個人用モードは画面、複数人モードは 404)。

## 確かめていないこと

- 本社PC の Windows での実行 (CI の Windows では突き合わせまで一致)。
- 本物のリポジトリの置き場での速さ。
