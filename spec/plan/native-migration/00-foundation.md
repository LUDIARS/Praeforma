# C++ 移行 段5: 共通の土台

決定は [../native-migration.md](../native-migration.md) §0 の 8。10 の範囲を同時に移すため、範囲ごとに置き場所を分け、共用の部品を先に置いた。

## 範囲

| 番号 | 範囲 | C++ (`native/src/pf/areas/`) | 状態と記録 |
|---|---|---|---|
| 01 | 複数人モードの認証、projects / members の書き込み | `a01_auth_projects` | 移植済み [記録](01-auth-projects.md) |
| 02 | WebSocket `/ws/edit` | `a02_collab` | 移植済み [記録](02-collab.md) |
| 03 | 企画概要書 | `a03_concept_sheets` | 移植済み [記録](03-concept-sheets.md) |
| 04 | Notion 同期 | `a04_notion_sync` | 移植済み [記録](04-notion-sync.md) |
| 05 | Studio と、UX の境界の候補に付ける Anatomia の根拠 | `a05_studio` | 移植済み [記録](05-studio.md) |
| 06 | 会話・ドメイン候補 | `a06_conversations` | 移植済み [記録](06-conversations.md) |
| 07 | Anatomia 突合・ドメイン定義の保存・Unity のシーン要件 | `a07_anatomia` | 移植済み [記録](07-anatomia.md) |
| 08 | Cc 連携・管理イベント・最近の出来事 | `a08_management` | 移植済み [記録](08-management.md) |
| 09 | 参照資料・フィードバック・アセット | `a09_references` | 移植済み [記録](09-references.md) |
| 10 | 受け入れの event・評価・終了、ブランチの写し | `a10_acceptance_events` | 移植済み [記録](10-acceptance-events.md) |
| 11 | 体系の組み立ての段 (Node 版に無い。チェーンの段と今の口が共に呼ぶ) | `a11_structure` | 定義は [spec-structure.md](../../interface/spec-structure.md) |
| 12 | ほかのサービスからの読み取り (Node 版に無い。設定したときだけ開く) | `a12_service_link` | 定義は [service-link.md](../../interface/service-link.md) |
| 13 | MONAD の画面 (UX・仕様・シーン) と、各サービスのシーンの確認 (Node 版に無い) | `a13_frontend` | 定義は [declared-frontend.md](../../interface/declared-frontend.md) |

2026-12-23 に 10 の範囲がすべて `feat/cpp-native` に入った。Node 版の API のルートはすべて転送の表 (`server/src/lib/native-routes/`) にある (`/api/health` は両方が自分で答える)。
`server/scripts/` の道具のうち、migrate・db-init・写しの書き出しも C++ に移した ([11-tools.md](11-tools.md))。Node 版だけに残るのは、SQLite から Postgres への写しと `env-cli` (Infisical)、Node のビルド用の道具。

## 1 つの範囲が持つファイル

- `native/src/pf/areas/aNN_*/` — 実装。`area.cpp` の `Area` に、使う口だけを入れて返す:
  `prepare` (HTTP を組み立てる前に部品を差し込む)、`routes` (API のルート)、`configure` (WebSocket など `HttpServerOptions` の設定)、`start` (背景処理)
- `native/cmake/areas/NN-*.cmake` — ソースとテストの一覧 (範囲を増やすときは `native/CMakeLists.txt` の `foreach` にも足す)
- `native/tests/areas/NN_*_tests.cpp` — ctest。期待値は `native/tests/fixtures/NN-*.json`
- `native/tests/parity/suites/NN-*.mjs` — Node 版との突き合わせ
- `server/src/lib/native-routes/NN-*.ts` — Node から C++ へ転送するルートと、C++ が受け持つ背景処理 (`background`)

`app.cpp`・`main.cpp`・`native/CMakeLists.txt`・`areas.*`・`native-forward.ts`・CI は範囲の作業では触らない。

## ドメイン

C++ のファイルは、必ず 1 つの Anatomia のドメインに入れる。正本は `spec/domains/*.domain.json` の `membership` で、
各ファイルの 1 行目の `// Domain: <name>` はその写し (AIFormat §C8.7)。ファイルを足すときは両方を同じ PR で書く。

| 場所 | ドメイン |
|---|---|
| `a01`・`auth/`・`local_access`・`origin` | `project-access` |
| `a02` | `collaborative-editing` |
| `a03`・`events/material` | `concept-sheet` |
| `a04` | `notion-sync` |
| `a05` | `studio` |
| `a06`・`a07`・`anatomia/`・`routes/export`・`routes/transition_schemas` | `screen-flow` |
| `a08`・`events/management` | `management-events` |
| `a09` | `reference-materials` |
| `a10`・`routes/acceptance*` | `acceptance-tracking` |
| `live_review/`・`routes/review_*`・`routes/revision_task*`・`libraries/` | `live-review` |
| `routes/` の layout・object・scene | `scene-editing` |
| `routes/` のその他・`git/`・`text/spec_terms` | `spec-authoring` |
| 起動・HTTP・DB・背景処理・JSON・zod・文字列・CLI | `native-server` |

番号の付いた `cmake/areas/`・`tests/parity/suites/`・`tests/fixtures/`・`tools/gen-NN-*` も、同じ番号の範囲のドメインに入れる。

Node 版 (`server/`) のファイルは、C++ の対応するファイルと同じドメインに 1 つずつ入れる。対応するものが無い Node 版だけの土台
(起動・SQLite との両対応・転送の表・ビルドの道具) は `node-server` に入れ、Node 版を消すときに一緒に消す。
`server/` 全体を受けるドメインは無いので、ファイルを足すときは `membership` にも足す。

## 共用の部品

範囲 (`areas/aNN_*`) どうしは include しない (AIFormat §C8.9)。2 つ以上で使うものは、ここの部品の側へ置く。

| 部品 | 役目 |
|---|---|
| `auth/identity` | `current_identity()` (Node の `getIdentity(c)`)。API のハンドラには認証済みの利用者が付く。別スレッドへは値を渡して `IdentityScope` を張る |
| `runtime/runtime` | 背景用のスレッドとタイマー。`every` は前の回が終わるまで重ねない。停止時に `on_stop` を逆順に呼び、仕事の終わりを待つ |
| `net/outbound` | 外向きの HTTP。失敗の文言は Node の `String(error)` と同じ (`detail.reason` に出る)。転送の追い方 (follow / manual / error) と 2 種類の時間切れを選ぶ |
| `net/whatwg_url` | `new URL(text)` と同じ URL の読み方 (09 と CLI が使う) |
| `json/v8_json_error` | `JSON.parse` が投げる文言 (09・10 と `routes/generation` が使う)。[説明](10-acceptance-events.md) |
| `text/code_points` | UTF-16 とコードポイントの変換 (JS の文字列の処理を写す所で使う) |
| `anatomia/client` | `domain-organization` と `domain-view`、名前の突合 |
| `events/management` | 管理イベントの発火点と送信側の間の口。送信は 08 |
| `events/material` | 企画概要書の材料が変わった通知。ルートの表で `app.cpp` が 1 か所で呼ぶ。受け手は 03 |
| `db/schema` | 使う Drizzle の表はすべて生成済み |
| `routes/export`・`routes/fragment_core` のヘッダ | 書き出しのモデル (`load_export_model`・`export_spec_markdown`)、版の材料 (`load_reconstruction_material`・`load_spec_head`) |
| `routes/generation` | `claude -p`。`Mode::plain` が `lib/llm.ts` の `runClaude` |

## 突き合わせ (`suite-parity.mjs`)

同じ手順を Node だけ・C++ 直・Node から転送の 3 構成 (複数人モードは前の 2 つ) に流し、応答・DB・代役が受けた要求を比べる。
各要求の期待する status を必ず書く (両方が同じ 500 でも一致に見えるため)。外部サービスと Cernere はすべてプロセス内の代役。
接続先がコードに固定されている外部 (Notion・Google など) は、suite の `originMap` で代役へ向ける。Node は `fetch-map.mjs`、C++ は `net/outbound` が同じ `PRAEFORMA_TEST_ORIGIN_MAP` を読む (行き先は 127.0.0.1 の http だけで、それ以外は起動しない)。

## この段で変えたこと

- Portus を `19a7c02` へ上げた。残り全部を受けるルートと、末尾の `/` の区別・HEAD をルータの設定で受けられるので、静的配信の段数ごとの表をやめた。`portus::postgres` は使わない (新しい Lorica が要る)。
- OPTIONS (CORS の preflight)・HEAD・表に無いパスの応答を Node 版と同じにした。Origin の無い書き込みは、表に無いパスでも 403。
- 複数人モードで起動できるようにした。PASETO の検証は Portus にある実装 (npm `paseto` 3.x と同じ条件) を使う。Portus のまま使うと決めた (native-migration.md §0 の 9)。`TokenVerifier` の後ろにあり、差し替えられる。
- `db/pg` は、値に NUL があれば Postgres が拒んだときと同じ失敗 (500) にする。
- `net/outbound` は、fetch が必ず付ける `accept: */*`・`accept-language`・`sec-fetch-mode`・`user-agent: node` を、指定が無ければ付ける。`accept-encoding` は付けない (圧縮された本文を解かない)。
- HTTP のワーカーを 48 本、背景用のスレッドを 16 本にした。Node 版は外の応答や CLI を待つ間もほかの要求に答えるが、C++ のハンドラは待つ間スレッドを塞ぐため。`suites/11-integration.mjs` で、16 件が待っていても答えることを確かめる。
- 停止するとき、外の応答・`claude`・git を待っている要求を打ち切る (`runtime` の `stop_flag`)。Node 版もすぐ終わる。
- 背景のタイマーは、イベントループが動く前に頼まれてもループの上でだけ作る。待ち行列が満杯のときは掛け直す。
- jsonb の列は、受ける本文と同じ 4096 段まで読む。
- 設定が壊れていて起動できないとき (`PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS` など) は、理由を出して終了コード 2 で終わる。
- 仕様の要件の読み取り (`lib/planning-requirements.ts`) は、Unity と Notion 同期が `routes/planning_requirements` を共に使う。
- 突き合わせの道具のポートは、OS が自動で配る範囲の外から選び、並べて走らせた検査とも重ならないようにした。応えたのが自分の起動したサーバかも確かめる (前は、別の構成のサーバへ要求が届いて時々落ちた)。
- `events::ManagementChange` に `origin` (human・ai・system。無ければ送信側が human) を足した。
- Node の転送は、要求の元のパスのまま渡す (解いたパスから作ると、末尾の `%20` などが落ちて別の id になっていた)。
- `llm_bad_json` に `detail.reason` が付いていなかったので、Node 版と同じ文言を付けた (`generation::extract` と画像の解析)。読み方も `JSON.parse` に合わせた (`parse_model_json`)。
  文言が絵文字の途中で切れるときだけ、Node 版の `\ud83d` の表記が U+FFFD になる。
- `anatomia_unreachable` に `detail.reason` が付いていなかったので、Node 版と同じに付けた (UX の境界の解析)。
- `write-parity.mjs` の仕様修正タスクが、構成ごとに違う本文のハッシュをそのまま比べて差になっていた。送った本文のハッシュと一致することを確かめる形にした。

## どの範囲にもある差 (直さない)

- Node 版のルータの `use('*')` が付いた所では、表に無いメソッドや下のパスでも認証と役割が先に見られ、401・403 になる。C++ 版は、どの範囲でも 404。
  中身は返さず、画面・SDK・Unity はどれも呼ばない経路なので、範囲ごとの受け口は足さない。
- 外部の応答が本文の途中で切れたときも、C++ 版は「繋がらない」と同じ扱い (`…_unreachable`)。Node 版は本文が読めない扱い (`…_bad_payload` など)。どちらも同じ status。見分けるには Portus の変更が要る。
- 外部を待つ時間は、C++ 版は本文を読み終えるまで、Node 版は応答の頭が届くまでの所がある。応答の大きさは C++ 版だけ 16 MiB まで。
- jsonb の値に数字だけのキーがあると、応答のキーの順が違うことがある (JS は数の昇順で先に並べる。C++ は保存された順)。値は同じ。
- 対にならないサロゲートは、C++ 版では U+FFFD として保存・表示する (Node 版は `\ud83d` の表記で返すか、jsonb に入る所では 500)。
