# C++ 移行 04: Notion 同期

正本は [notion-sync.md](../../feature/notion-sync.md)。挙動は Node 版をそのまま写した。

## 移したもの

| 経路・処理 | C++ (`native/src/pf/areas/a04_notion_sync/`) |
|---|---|
| `GET・PUT /notion-sync`、`POST /notion-sync/run`、`POST /notion-sync/retry-confirmed-absent` | `area.cpp` |
| 同期の本体 (取り込み → 処理結果のコメント → 仕様 → スプリント)、送信待ちの配送、定期同期 | `notion_sync.cpp` |
| 設定・送信待ち・断片の版の表と、project ごとのロック | `notion_store.cpp` |
| カードに書く内容、カードから読む内容、Pf 管理のブロック | `notion_content.cpp` |
| Notion API の送り口、失敗の分類、データソース 1 つへの読み書き | `notion_http.cpp`・`notion_board.cpp` |
| 仕様の要件 (`lib/planning-requirements.ts`) | 07 の `a07_anatomia/planning_requirements.cpp` を使う |

4 経路と背景処理 `notion-sync` を転送の表 (`server/src/lib/native-routes/04-notion-sync.ts`) に載せた。

## 動かすときの注意

- 転送する構成では、定期同期は C++ だけが動かす。**`PRAEFORMA_NOTION_TOKEN` と `PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS` を C++ 側にも渡す。** 渡さないと Node も C++ も定期同期をしない (`GET /notion-sync` の `tokenConfigured`・`periodicEnabled` が false になる)。
- 取り込んだ断片の管理イベントは、同期を動かした側だけが送る。Concordia の送り先は Node と C++ の両方に同じものを渡す ([08-management.md](08-management.md))。
- 送信待ちの内容 (`payload`) と出典 URL は Node 版と 1 バイトも変わらないので、Node と C++ を切り替えても、送ったカードを送り直さない。

## 分かったこと

- 同時に走る同期の上限は 10 件。上限は Node のプールの上限の半分で、`db/connection.ts` が `max: 20` にしている (指示書の 5 件は、pg の既定の 10 から数えた値だった)。
- 失敗は 2 通りに分かれる。応答の形が違っても `results` が無い・id の形が違うものは「結果が分からない」(502)、`null` の行や `properties` の無い行は JS の TypeError なので 500 `notion_sync_failed`。C++ は `js_value.hpp` で `a.b` と `a?.b` を書き分けて同じにした。
- 作成とコメントは、送る前に `create_state='uncertain'` を書く。代役が要求を受けた時点の表も突き合わせに入れて、順番を確かめている。
- 429 の待ち時間は DB (project ごと) とプロセス (token 全体) の両方に残る。`retry_at` を消しても、プロセスが覚えている間は送らない。
- 設定の一意制約の違反は、文言がサーバの言語で変わるので文では見分けない。書き込みに失敗した後、同じデータソースとチームの行がほかの project にあるかを見て 409 にする。
- サーバを止めると、同期中の要求をすぐ打ち切り、`last_status` に `notion_outcome_uncertain` を残して終わる (応答しない代役で確かめた。手動・定期とも 0.1 秒以内に終了し、ロックは残らない)。送った後だった作成は、次の同期で出典 URL から照合される。

## 残した差

| 差 | Node 版 | C++ 版 |
|---|---|---|
| 転送する構成で同期が 5 分を超えるとき | 待ち続ける | 502 `native_unavailable`。C++ の同期は続き、結果は `lastStatus` に残る |
| 手動同期の途中で相手が接続を強制的に切ったとき | 最後まで続ける | 打ち切ることがある (結果は「分からない」として残る) |
| Notion の応答が 16 MiB を超えるとき | 読む | 結果が分からない (502) |
| ブロックの入れ子が 200 段を超えるとき | 読み続ける | 結果が分からない (502) |
| ISO 8601 でない・時差の無い `last_edited_time` | V8 の旧形式の解釈で読むことがある | 結果が分からない (502)。Notion は必ず `Z` 付きで返す |
| 429・4xx の応答の本文が途中で切れたとき | status だけで決める (429 なら待つ時刻を残す) | 結果が分からない (502)。作成の途中なら、カードは手で解除するまで保留になる |
| `PRAEFORMA_PUBLIC_URL` が国際化ドメインのとき | 動く | 同期は 500 `notion_sync_failed` |

## 検査

- `native/tests/parity/suites/04-notion-sync.mjs`: 設定、取り込み、公開、上流の失敗、101 件のスプリント、token 無し、定期同期、管理イベント、複数人モードの 9 組。応答のほか、代役が受けた要求の順番と本文、設定・送信待ち・断片の版・断片・`audit_log` の表を比べる。相手は代役だけ。
- `native/tests/areas/04_notion_sync_tests.cpp`: 分類・検査・公開する内容・日付を Node で作った期待値 (`fixtures/04-notion-sync.json`、作るのは `native/tools/gen-04-notion-sync-fixtures.mjs`) と比べる。Node 版の augur 契約 C-17〜C-20 もここで見る。

## 確かめていないこと

- 本物の Notion (TLS を含む)。代役だけで確かめた。
- 1 回 15 秒の時間切れ (共用の `net/outbound` の ctest に任せた)。
- 11 件目の同期を断るところ。
- 本社PC の Windows での実行 (CI の Windows では突き合わせまで一致)。
