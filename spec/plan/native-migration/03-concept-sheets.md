# C++ 移行 段5: 03 企画概要書

仕様の正本は [../../feature/concept-sheet.md](../../feature/concept-sheet.md) (PF-CS-*)。C++ は `native/src/pf/areas/a03_concept_sheets/`。

## 移したもの

| 経路 | 中身 |
|---|---|
| `GET /concept-sheets` | 一覧 (最新版、鮮度、画像と紙面を含めない) |
| `GET /concept-sheets/generation` | 生成の状態と、自動更新の予約の時刻 |
| `GET /concept-sheets/:id`、`GET /concept-sheets/:id/versions/:rv` | 最新版と、版ごとの取得 |
| `POST /concept-sheets/generate` | 作成・作り直し。受け付けて 202 を返し、裏で Codex を呼ぶ |
| `PUT /concept-sheets/:id/auto-update` | 自動更新の入切 |
| `DELETE /concept-sheets/:id` | 版一致の削除と、使われなくなったビジュアルの片付け |

背景処理 `concept-sheet-auto-update` (最後の変更から 10 分、失敗したものは次の変更まで作らない、起動時に予約し直す) も C++ が受け持つ。

| ファイル | Node 版 |
|---|---|
| `area.cpp` | `routes/concept-sheets.ts`、`lib/concept-sheet-records.ts`、`index.ts` の配線 |
| `store` | `db/concept-sheet-reads.ts`・`concept-sheet-persistence.ts`・`project-catchcopy-persistence.ts` |
| `material` | `lib/concept-sheet-sources.ts`・`-freshness.ts`・`-auto-targets.ts` |
| `candidates` | `lib/concept-sheet-candidates.ts`・`-input.ts`、`shared/project-visual.ts` の既定の候補 |
| `writer` | `lib/concept-sheet-prompt.ts`・`-design-check.ts`・`-writer.ts` |
| `sheet_html` | `shared/concept-sheet-html.ts` の検査 |
| `astra` | `lib/astra-cli.ts` |
| `generation`・`jobs`・`auto_update` | 同じ名前の `lib/concept-sheet-*.ts` |

移していないもの: SQLite 用の `concept-sheet-sqlite.ts`。`finalizeConceptSheetHtml` と `shared/concept-sheet-index.ts` は web だけが使う。`shared/catchcopy.ts` は UX/ゴールと一緒に移し済み。

## 分かったこと

- 生成は背景用のスレッドを 1 本ふさぐ (直しも入れて最長 40 分)。全体で同時に 2 本までなので、4 本のうち 2 本は必ず空く。DB の接続は CLI を待つ間は持たない。
- 停止では予約を解除し、子プロセスを木ごと止める。打ち切った生成は保存も「失敗」の記録もしない。
- HTML の検査の正規表現は `i` だけで `u` が無いので、大小の同一視は ASCII だけ (`ſ` は `s` に当たらない)。`\s` は JS の空白。UTF-16 の列で写し、どの検査も入力の長さに比例する時間で終わる。
- 材料の digest は `JSON.stringify` の文字列から作るので、キーの順も Node 版のまま。片方で作ったシートが、もう片方で「古い」にならないことを突き合わせで確かめた。
- `PRAEFORMA_TEST_AUTO_UPDATE_QUIET_MS` (1〜600000) は突き合わせ用に静かな時間を短くする。普段は設定しない。

## 確かめ方

- `native/tests/parity/suites/03-concept-sheets.mjs`: 個人用モード、自動更新 (静かな時間を 1.5 秒にして最後まで)、複数人モードの役割。Codex は偽の CLI で、引数・標準入力・渡した画像・作業場所の中身も比べる。
- `native/tests/areas/03_concept_sheets_tests.cpp`: HTML の検査と文言の確認 (境目の文字と乱数の入力)、出力の確認、依頼文、候補の既定、画像の確認の期待値は `native/tools/gen-03-concept-sheets-fixtures.mjs` で Node 版から作る。生成の枠、10 分の待ち、予約し直し、Codex の時間切れと打ち切りも見る。
- 使い捨てのスクリプトで 1 回確かめたもの (リポジトリには無い): 予約を残して止めて起動し直すと予約し直して作る。生成中の SIGTERM で 1 秒かからず終わり、子と孫のプロセス・一時フォルダ・書きかけの版が残らない。

## 残した差

- Codex が標準入力を最後まで読まずに終わったとき、Node 版は `astra_unavailable`、C++ 版は終了コードで決める (0 以外なら `astra_failed`)。Node 版の結果はパイプへの書き込みとの競争で決まる。
- Codex の結果のファイルが 16 MiB を超えたら、読まずに `astra_no_output` にする (Node 版は上限なし。紙面の上限は 300,000 バイト)。
- 停止の途中など背景の仕事を受け付けられないとき、`POST /generate` は 429 `concept_sheet_generation_busy` を返す (Node 版には無い状態)。
- 出力の JSON にある対にならないサロゲートは U+FFFD になる (`json/js_parse` の決まり)。

## 確かめていないこと

- 本物の Codex CLI での生成。
- Windows での動き (`codex.exe` の探し方、一時フォルダの片付け、子プロセスの停止)。
