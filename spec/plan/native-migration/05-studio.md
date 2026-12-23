# C++ 移行 段5 範囲05: 要件定義モード (Studio) と、UX の Anatomia の根拠

共通の決まりは [00-foundation.md](00-foundation.md)。機能の正本は [../../feature/studio.md](../../feature/studio.md) と [../../feature/ux-core-design.md](../../feature/ux-core-design.md)。

## 移した経路

`/api/projects/{pid}/studio`: `POST /ingest`・`/suggest`・`/anatomia-link`、`GET /graph`、`POST /graph/nodes`・`PATCH・DELETE /graph/nodes/{nid}`、`POST /graph/edges`・`DELETE /graph/edges/{eid}`。
`/api/projects/{pid}/ux-design`: `POST /scenarios/{scenarioId}/proposals/{proposalId}/anatomia-evidence`。背景処理は無い。

| C++ (`native/src/pf/areas/a05_studio/`) | Node |
|---|---|
| `studio.cpp` | `routes/studio.ts` |
| `evidence.cpp` | `routes/ux-design.ts` の anatomia-evidence |
| `graph.*` | `lib/anatomia-graph/` (読み取りと、300 件までの選び方) |
| `suggest.*` | `lib/llm.ts` の指示文と出力の整え方 |
| `sql.hpp` | この範囲の SQL の部品 |

転送の打ち切りは、`claude -p` を待つ 2 本が 130 秒 (C++ 側 120 秒)、`anatomia-link` が 40 秒 (15 秒 × 2 回)、根拠が 55 秒 (15 秒 × 3 回)。

## 分かったこと

- `suggest` の指示文は、Node 版が `.filter(Boolean)` で区切りの空行も落とす。`ingest` は落とさない。
- claude の出力の型ゆれは `String(x)` で読む (配列は `,` でつなぎ中の `null` は空、オブジェクトは `[object Object]`)。`.map` が無い・要素が `null` のときは TypeError なので 500 `internal_error`。
- グラフの検索語は `toLowerCase` の後に `/[^\p{L}\p{N}_]+/u` で切り、UTF-16 で 2 単位以上のものを使う。濁点の結合文字 (U+3099) では切れ、`𠮷` は 1 文字でも残る。
- `Object.fromEntries` の並びは、配列の添字になる名前 ("7" など) が先。名前の前後の空白と大文字小文字を除いて当たる最初のドメインを使うので、並びまで写した。
- 根拠の `sourceRevision` は、選んだグラフの `JSON.stringify` の sha256。キーの順まで同じ文字列にしている。
- `anatomia-link` は 1 行ずつ書く (トランザクションではない)。既にある辺も `edge_count` に数える。相手の失敗は `code_graph_runs` に残してから返す。
- `llm_bad_json` の `reason` は担当10 の `v8_json_error` に `SyntaxError: ` を付けたもの。JSON の取り出しは仮に `suggest.cpp` の `model_json` に持つ (共用の `generation::extract` には `reason` が無く、数の読み方も `JSON.parse` と違う)。
- claude と Anatomia を待つ間は、DB の接続を返しておく。

## 残した差

- **Anatomia の応答が本文の途中で切れたとき**: Node 版は 502 `anatomia_bad_payload`、C++ は 502 `anatomia_unreachable`。`net::request` が頭の後の失敗を区別しないため。応答の前に切れたときは同じ。
- **Anatomia の応答の時間切れ**: Node 版の 15 秒は応答の頭まで、C++ は本文の終わりまで。
- **グラフの大きさ**: Node 版は上限なし、C++ は 128 MiB (超えると `anatomia_unreachable`)。
- **文字の版**: 検索語の文字の種類は、システムの ICU の Unicode の版で決まる。ICU 74 (Unicode 15.1) と Node 22 (Unicode 17) では、後から加わった 9,035 文字だけ違う。両方にある文字は全部同じ (ctest)。
- **絵文字の途中で切れる 200 文字目・500 文字目**: Node 版は応答に `\ud83d` と書き、C++ は U+FFFD。JSON の対にならないサロゲートと同じ既存の差。

## 確かめ方

- ctest `studio` (期待値は `native/tools/gen-05-studio-fixtures.mjs` → `native/tests/fixtures/05-studio.json`): 文字の種類を全コードポイント、グラフの選び方と形の違う本文 36 件、指示文 6 件、出力の取り出し方と整え方 36 件 × 2。
- 突き合わせ `native/tests/parity/suites/05-studio-*.mjs` (下ごしらえと代役は `suites/05-studio/shared.mjs`): 提案・グラフ・根拠・接続先なし・複数人モードの role。

## 確かめていないこと

- 本物の claude・Anatomia への接続、Windows での動作。
- 120 秒・15 秒の時間切れそのもの (外向きの HTTP の時間切れの文言は `foundation` の ctest にある)。
