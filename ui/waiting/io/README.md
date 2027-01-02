# シーンごとの IN/OUT

<!-- node ui/tools/build.mjs が作る。手で直さない -->

シーンが、どの操作に何を渡し、答えのどの欄を使うか。宣言と操作の形から作る。同じ名前の `.json` は機械が読む物、`.md` は人が読む物で、中身は同じ。

| シーン | 題 | 読む | 行う | まだ口が無い物 |
|---|---|---|---|---|
| [`about`](about.md) | 概要 | 4 | 2 |  |
| [`actors`](actors.md) | アクター | 2 | 1 |  |
| [`aim`](aim.md) | UX の狙い | 2 | 3 |  |
| [`all-sheets`](all-sheets.md) | 企画概要書の一覧 | 1 | 0 | 1 |
| [`boundaries`](boundaries.md) | コアドメインの境界 | 1 | 3 |  |
| [`boundary`](boundary.md) | 境界を直す | 1 | 3 | 4 |
| [`branches`](branches.md) | ブランチの設計データ | 1 | 0 |  |
| [`code-domains`](code-domains.md) | コードのドメイン | 2 | 3 |  |
| [`constraints`](constraints.md) | 制約 | 1 | 3 |  |
| [`data`](data.md) | データ設計 | 1 | 1 | 1 |
| [`data-set`](data-set.md) | データの集まりの中身 | 1 | 4 | 4 |
| [`domain`](domain.md) | ドメインの中身 | 1 | 3 |  |
| [`domain-ideas`](domain-ideas.md) | 足すとよいドメイン | 1 | 2 |  |
| [`domains`](domains.md) | ドメイン | 1 | 1 |  |
| [`exports`](exports.md) | 書き出し | 1 | 0 | 1 |
| [`flow`](flow.md) | 画面と遷移 | 1 | 1 |  |
| [`flow-screen`](flow-screen.md) | 画面の部品と遷移 | 1 | 3 |  |
| [`fragments`](fragments.md) | 断片 | 1 | 2 | 1 |
| [`handoff`](handoff.md) | 実装の依頼 | 1 | 2 |  |
| [`layouts`](layouts.md) | シーンの登録 | 2 | 1 |  |
| [`manual`](manual.md) | 説明書の中身 | 2 | 3 | 2 |
| [`manuals`](manuals.md) | 説明書 | 2 | 1 | 1 |
| [`map`](map.md) | 遷移図 | 1 | 0 |  |
| [`project`](project.md) | ダッシュボード | 4 | 0 |  |
| [`projects`](projects.md) | プロジェクト | 1 | 1 |  |
| [`review`](review.md) | 仕様確認 | 3 | 1 |  |
| [`revision`](revision.md) | 指摘の中身 | 2 | 3 | 1 |
| [`revisions`](revisions.md) | 仕様修正 | 1 | 0 |  |
| [`scenario`](scenario.md) | シナリオの中身 | 2 | 4 | 2 |
| [`scenarios`](scenarios.md) | シナリオ | 1 | 1 |  |
| [`sheet`](sheet.md) | 企画概要書の中身 | 3 | 3 | 1 |
| [`sheet-old`](sheet-old.md) | 企画概要書の前の版 | 1 | 0 |  |
| [`sheets`](sheets.md) | 企画概要書 | 3 | 1 | 1 |
| [`spec-book`](spec-book.md) | 体系 | 2 | 1 |  |
| [`spec-map`](spec-map.md) | 仕様のまとまり | 1 | 0 |  |
| [`spec-terms`](spec-terms.md) | 仕様の計測と契約 | 1 | 3 | 3 |
| [`sprint`](sprint.md) | スプリントの中身 | 3 | 6 | 3 |
| [`sprints`](sprints.md) | スプリント | 1 | 1 |  |
| [`studio`](studio.md) | 要件定義 | 2 | 3 |  |
| [`studio-target`](studio-target.md) | 仕様を具体にする | 2 | 5 | 1 |
| [`talk`](talk.md) | 仕様の会話 | 2 | 3 | 1 |
| [`versions`](versions.md) | 版と再構築 | 2 | 3 |  |
| [`visual`](visual.md) | 画像 | 1 | 2 |  |
| [`visuals`](visuals.md) | ビジュアル | 1 | 0 |  |
