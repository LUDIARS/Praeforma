# MONAD 対応・バックエンド先行 (候補)

基準: Praeforma main ecba26717edfcce7de31acee2e5d25bdc074e4ac (#97)。#95/#96 の宣言と #97 の修正を残す。AIFormat は main 9a52ab3 が現行規則で、MONAD の #56 (9b27fe0e) は未採用の候補として参照する。UI、鍵、DB の移行、実データ、本番切替、TS 削除は行わない。

## 境界と順序

1. 各操作の値の持ち主を既存の C++ サーバと DB で特定する。新しい書き手・正本は増やさない。既存 HTTP と宣言画面の読み取りを同じ処理に揃える。
2. 値の判断は持ち主で行う。ほかの機能から見るデータは読取値とし、採否、状態遷移、保存を横から実行しない。
3. 今回の会話投影は JSON 契約の境界処理であり、正式な MONAD コアの実装完了ではない。既存 API を壊さず、今後 #56 確定後に型を持つ純粋な判断と I/O の端を分ける。読み取り・保存の速度を測定し、劣化を根拠なく許容しない。
4. 認可は操作ごとに既存の本人・プロジェクト権限を確認する。長時間処理は既存画面宣言が挙げる受付・進行表示・完成の契約を確定し、重複依頼を防いでから移す。
5. 宣言画面の契約は #95/#96 の既存宣言が正本。定義の変更なしで利用できるかを操作ごとに確認する。

## 初回の実装範囲

- `talk.show`: 既存 HTTP GET の会話・発言を同じ取得処理から読み、既存宣言の必要項目だけを /ui/v1/sync で出す。
- `talk.proposals`: 発言を読んで、保存された提案の位置・採否、および仕様・遷移・部品の表示用文を返す。ユーザー発言を提案としない。未知の提案種別は失敗。採用・LLM 呼出や DB 更新はしない。ラベルのない仕様提案では画面モデルを取得しない。
- 会話読取の純粋投影試験と実 DB 使用の door 試験を追加。実 DB の試験環境がない場合は未確認として扱う。全サービスの性能、clang/MSVC、sanitizer、正式 CI は別途確認する。
- `ui/interface/praeforma.operations.json` はバックエンドの契約表であり、画面の描画・宣言や既存 UI の変更ではない。waiting 側の凍結した宣言は変更しない。

## 残りの操作

`ui/waiting/載せ替えに要る事.md` は 44 場面、121 操作 (既存 HTTP にある 96、新規予定 25) を示す。確認の対象は「HTTP 入口がある」と「宣言画面から安全に使える」を分ける。現行の /ui/v1 の 19 操作に追加する。すでに HTTP に対応する操作を重複実装せず、役割・入力上限・出力形・人間の承認を守る。既存 96 のうち今回の追加は talk.show の 1 件であり、既存 19 との重複を含む残件は契約照合で確定する。

| 分類 | 予定操作（元の25件） |
|---|---|
| データ | data.sets-save, data.sets-remove, data.fields-save, data.fields-remove |
| 会話・書出し | talk.proposals (今回候補), exports.text |
| マニュアル | manuals.make, manuals.revise |
| 改訂 | revisions.moves |
| シナリオ | usecases.save, scenarios.scene, boundaries.drafts, boundaries.draft, boundaries.drop, boundaries.settle |
| 企画概要 | sheets.all, sheets.make |
| 仕様 | fragments.add, specs.measure, specs.contract, specs.untie, rebuilds.review, rebuilds.mark, rebuilds.apply, specs.adopt |

次は読取の exports.text、sheets.all、revisions.moves、boundaries.drafts などを既存の所有者の取得・集約から公開する。書込・削除・採否は既存業務ルールと役割を再利用し、既存 HTTP と結果を比較する。新規の状態保存を要する操作、長時間 AI 処理と実際のデータ移行は別の段とする。現行 main の固定依存 Celeritas の変更は別途の承認事項で、この候補に混ぜない。
