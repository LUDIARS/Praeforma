# C++ 移行 段5 の 09: 参照資料・フィードバック・アセット

Node 版の `server/src/routes/references.ts`・`reference-content.ts`・`feedback.ts`・`assets.ts` を `native/src/pf/areas/a09_references/` へ移した (2026-12-23)。
挙動は Node 版のまま。仕様は変えていない。

## 移した経路 (16 本)

| 群 | 経路 (`/api/projects/{pid}` から) | C++ |
|---|---|---|
| 参照資料 | `GET・POST /references`、`DELETE /references/{rid}`、`GET /references/{rid}/content` | `references.cpp`、本文の取得は `reference_content.cpp` |
| 指摘 | `GET・POST /feedback`、`GET・PATCH /feedback/{fid}`、`POST /feedback/{fid}/comments` | `feedback.cpp` |
| アセット | `GET・POST /assets`、`PUT /assets/links`、`PATCH・DELETE /assets/{aid}`、`POST /assets/{aid}/presign`、`PUT /assets/{aid}/upload-stub` | `assets.cpp` |

転送の表は `server/src/lib/native-routes/09-references.ts`。本文の取得だけ転送の打ち切りを 310 秒にした。背景処理は無い。

## 分かったこと

- `z.string().url()` は `new URL()` が投げるかどうかだけを見る (`notion:x` や `mailto:` も通る)。Lapilli の URL は国際化ドメイン名を拒み、特別でない scheme のホストを検査しないので、`net/whatwg_url.*` に `new URL` の読み方を写した。国際化ドメイン名は ICU の UTS #46 で変換し、双方向の文字の決まりだけは Node (ada) の緩い読み方に合わせた。
- Confluence の `blob:https://<設定した origin>/…/pages/1` は、`URL#origin` が中身の origin を返すので Node 版でも通る。同じにした。資格情報の送り先は設定した origin だけなので変わらない。
- token が無いときは 501 ではなく 502 `fetch_failed` (`NOTION_INTEGRATION_TOKEN not set` など)。`reference-content.ts` の先頭のコメントは 501 と書いているが、501 になるのは対応していない種類だけ。
- 相手の JSON が読めないときの `message` は V8 の `JSON.parse` の文言、形が違うときは V8 の `TypeError` の文言 (`(body.results ?? []).map is not a function` など) がそのまま出る。前者は `json/v8_json_error` を使い、絵文字の途中で切れた文言も `\ud83d` の表記まで同じにする。
- 相手の `title` は型を検査せずに応答へ出る (数やオブジェクトでもそのまま)。
- `PATCH /assets/{aid}` は本文を zod で検査しない。値は node-postgres の `prepareValue` の文字列化 (配列は Postgres の配列の書き方、オブジェクトは JSON) で保存されるので、`rows.cpp` に写した。対象が無くても 200 で、本文は `{}`。
- `PUT /assets/links` は削除と追加が別のトランザクション。追加に失敗すると 500 で、元の結び付けは消えたまま。
- 本文を取りに行く間は DB の接続を返す。

## Unity (`PraeformaApi.cs`) が送る形

- 書き込みに Origin を付けないので、個人用モードでは今の Node 版と同じく 403 `local_origin_required`。
- `JsonUtility.ToJson` は入れていない文字列を `""`、配列を `[]` で出す (Unity の仕様からの推測。エディタでは動かしていない)。その形だと複数人モードでも、参照資料の追加は `kind: ""` で 400、指摘の追加は位置が空なら 400、`layout_id: ""` は外部キーで 500 になる。Node 版も C++ 版も同じ。直していない。

## 確かめ方

- ctest `praeforma_native_references`: `new URL`・Confluence の要求の組み立てと本文の文字化を、Node で作った期待値 (`native/tools/gen-09-references.mjs` → `native/tests/fixtures/09-references.json`) と比べる。
- 突き合わせ `native/tests/parity/suites/09-references.mjs`: 8 つの suite。Notion・Google Docs・Confluence は代役で、受けた要求 (ヘッダと転送の追い方を含む) も比べる。

## 残した差

- 相手の応答は 16 MiB まで (超えると `fetch failed`)。Node 版は上限なし。
- Notion・Google の打ち切りは、Node 版が接続 10 秒・応答の始まり 300 秒・本文の途切れ 300 秒 (undici の既定)、C++ は全体で 300 秒。文言は同じ `fetch failed`。
- `new URL` のうち、`xn--xn--` のように壊れた punycode のラベルを Node が受けて C++ が拒むことがある (双方向の文字を含む乱数のホスト 6000 件で 3 件)。

## 確かめていないこと

- 本物の Notion・Google・Confluence への接続、TLS を通した取得。
- Confluence の 30 秒と、Notion・Google の 300 秒の時間切れ (待つ検査は入れていない)。
- Windows でのビルドと、Unity エディタからの実際の要求。
