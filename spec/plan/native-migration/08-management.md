# C++ 移行 段5-08: Cc 連携・管理イベント・最近の出来事

決定と段は [../native-migration.md](../native-migration.md) §0 の 8、共通の土台は [00-foundation.md](00-foundation.md)。
仕様の正本は `spec/feature/screen-flow.md` §6、`spec/feature/cc-management-events.md`、`spec/feature/project-dashboard.md`。

## 移したもの

| 経路・処理 | Node | C++ (`native/src/pf/areas/a08_management/`) |
|---|---|---|
| `GET /cc/status`・`POST /cc/send`・`POST /cc/sync` | `routes/cc.ts`・`lib/cc-client.ts`・`lib/export/spec-slice.ts` | `cc_routes`・`cc_client`・`spec_slice` |
| run の状態の取り込み (30 秒ごと、`cc-sync`) | `index.ts` のタイマー | `area.cpp` の `start` |
| 管理イベントの送信 | `lib/management-*.ts` | `management_event` (内容・送り先・1 回の送信)、`management_queue` (待ち行列) |
| 監査から通知への対応 | `lib/management-audit-actions.ts` | `events/audit_actions`。`http/api.cpp` の `record_audit` が使う |
| `GET /events` | `routes/project-events.ts`・`lib/project-events.ts` | `project_events` |

発火点: `record_audit` の対応表にある 16 の操作、断片の登録、再構成の確定 (`confirm`・`decide`)。
Notion 同期 (04) と会話の適用 (06) は `events::publish_management_change` を呼ぶ。`PUT /domain-definitions/:did` (07) は `record_audit` を通れば送られる。

## 転送の変更

C++ が管理イベントを送れるようになったので、送信が有効なときも書き込みを C++ へ渡す (`shouldForward` をやめた)。
イベントは書き込みを処理した側だけが送る。C++ に繋がらず Node 版が処理した書き込みは Node 版が送る。

- **Node と C++ の両方に同じ `CONCORDIA_MANAGEMENT_EVENTS_URL` / `CONCORDIA_URL` を渡すこと。** 片方だけに設定すると、もう片方が処理した書き込みは通知されない。
- ライブレビューの「シーンに反映」は、転送する構成ではいつも C++ が行う。C++ に繋がらないとき Node 版は、管理イベントの有無によらず 409 `revision_layout_apply_unavailable` を返す。
- `/cc/sync` は終わっていない run を 1 件ずつ、それぞれ 30 秒まで待つ。件数で延びるので転送の打ち切りを 300 秒にした (Node の `fetch` が応答の頭を待つ上限と同じ)。

## 分かったこと

- `CONCORDIA_URL` は Cc の接続先と管理イベントの両方に効く。`PRAEFORMA_CC_URL` は空文字でも `CONCORDIA_URL` へ落ちない (`??`)。`CONCORDIA_MANAGEMENT_EVENTS_URL` は空白だけなら落ちる (`||`)。
- 断片の抜粋は UTF-16 の 80 で切るので、絵文字の途中で切れると `JSON.stringify` は `\ud83d` のように半分だけを出す。UTF-8 の文字列では持てないため、本文を直接組み立てる。
- 最近の出来事の時刻は、断片と監査が timestamptz、版の記録が text。text は ISO 形式か、数字だけなら ms。
- Node 版の `DELETE /specs/:sid` は無い id でも監査に残し、イベントを送る。そのまま写した。
- 同じ `run_id` が 2 回返ると `cc_links` の一意制約で 500 になり、監査は残らない (Cc 側の run は動いている)。そのまま写した。
- `spec_version_logs` のトリガーは id を `md5(random())` で作るので、突き合わせでは除く。

## 残した差

- 送り先の末尾にある中身の無い `?`・`#` は落ちる (送る先は同じ)。日本語などの IDN のホスト名は不正な送り先として扱う。
- 版の記録の時刻が ISO でも数字でもない文字列なら出さない (Node 版は V8 の `new Date` が読めれば出す。今の書き手はすべて ISO)。

## 検査

- ctest `management`: 期待値は Node 版のコードから作る (`native/tools/gen-08-management-fixtures.mjs`)。送り先・イベントの本文・操作の対応・応答の分類・状態の畳み方・対象の節・出来事の併合と、差し替えた時計での待ち行列 (順番・重複・1000 件・5 秒から 5 分・4xx・停止)。
- 突き合わせ `suites/08-management.mjs`: Cc (送出・各状態・失敗・未設定・繋がらない・テンプレート無し・30 秒ごとの取り込み)、管理イベント (上の発火点、500 の後の再送、403、二重に送らないこと)、最近の出来事、複数人モードの各 role。

`PUT /domain-definitions/:did` (07)・Notion 同期 (04)・会話の適用 (06) からの送信は `suites/11-integration.mjs` と `suites/04-notion-sync.mjs` で見る。

## 確かめていないこと

- 本物の Concordia・Cernere との接続 (代役だけ)。https の送り先への送信。
- 本社PC の Windows での実行 (CI の Windows では突き合わせまで一致)。
