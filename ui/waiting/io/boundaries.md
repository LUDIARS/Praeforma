# コアドメインの境界 (`boundaries`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

AI の案を、人が採用、却下、分割、統合します。

開く所: `#boundaries`

受け取る値 (`#boundaries?名前=値`): `project`、`id`

必須パーツ:

- `boundary-list`: 企画の核をどこで区切るかを、AI の案を見て人が決める

## 読む

### `scenarios.show`

シナリオ 1 つと、使う場面、境界の案、決めた事、証拠、画面の流れ。段は `read`。使うパーツ: `boundary-list`

今の口: `GET /api/projects/:project/ux-design/scenarios/:id/workspace`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `workspace.decisions` | 並び | 必ず |
| `workspace.decisions[].action` | `accept` `reject` `revise` `split` `merge` | 必ず |
| `workspace.decisions[].createdAt` | ISO 8601 の時刻 | 必ず |
| `workspace.decisions[].decidedBy` | 文字 | 必ず |
| `workspace.decisions[].id` | 文字 | 必ず |
| `workspace.decisions[].rationale` | 文字 | 必ず |
| `workspace.decisions[].resultBoundaries[].classification` | `core` `supporting` `generic` | 必ず |
| `workspace.decisions[].resultBoundaries[].in_scope` | 文字の並び | 必ず |
| `workspace.decisions[].resultBoundaries[].name` | 文字 | 必ず |
| `workspace.decisions[].resultBoundaries[].responsibility` | 文字 | 必ず |
| `workspace.latestAnalysis.status` | `running` `completed` `error` | 無い時がある |
| `workspace.proposals[].alternatives` | 文字の並び | 必ず |
| `workspace.proposals[].assumptions` | 文字の並び | 必ず |
| `workspace.proposals[].businessRules` | 文字の並び | 必ず |
| `workspace.proposals[].classification` | `core` `supporting` `generic` | 必ず |
| `workspace.proposals[].collaborations` | 文字の並び | 必ず |
| `workspace.proposals[].confidence` | 整数 (空あり) | 必ず |
| `workspace.proposals[].existingDomainRefs` | 文字の並び | 必ず |
| `workspace.proposals[].humanQuestions` | 文字の並び | 必ず |
| `workspace.proposals[].id` | 文字 | 必ず |
| `workspace.proposals[].inScope` | 文字の並び | 必ず |
| `workspace.proposals[].isCurrent` | 真偽 | 必ず |
| `workspace.proposals[].name` | 文字 | 必ず |
| `workspace.proposals[].outOfScope` | 文字の並び | 必ず |
| `workspace.proposals[].purpose` | 文字 | 必ず |
| `workspace.proposals[].rationale` | 文字 | 必ず |
| `workspace.proposals[].responsibilities` | 文字の並び | 必ず |
| `workspace.proposals[].revision` | 整数 | 必ず |
| `workspace.proposals[].status` | `pending` `accepted` `rejected` `externalized` | 必ず |
| `workspace.proposals[].unresolvedQuestions` | 文字の並び | 必ず |
| `workspace.proposals[].useCaseIds` | 文字の並び | 必ず |
| `workspace.scenario.name` | 文字 | 必ず |
| `workspace.scenario.revision` | 整数 | 必ず |
| `workspace.useCases` | 並び | 必ず |

1 件も無い時: 「案はまだありません。使う場面を書いてから作ります。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_canvas_not_found`: このシナリオの画面の流れが見つかりません。

## 行う

### `scenarios.analyze`

使う場面から、コアドメインの境界の案を AI に作らせる。段は `human`。行う前に確かめる。使うパーツ: `boundary-list`

今の口: `POST /api/projects/:project/ux-design/scenarios/:scenario/analysis`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `note` | 文字 | 任意 | 入力欄「気を付けてほしい事」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `scenario` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `expected_revision` | 整数 | 必須 | `{$reads.one.workspace.scenario.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_scenario_revision_conflict`: ほかの人が先にシナリオを変えました。新しい中身を確かめてください。
- `ux_analysis_stale`: 案を作った後に、シナリオが変わりました。案を作り直してください。
- `ux_analysis_failed`: 案を作れませんでした。
- `unknown_or_empty_use_case_selection`: 使う場面を 1 つ以上書いてください。
- `anatomia_repo_unset`: コード解析のリポを、まだ決めていません。
- `llm_boundary_reference_mismatch`: AI の返事が、使う場面と合いませんでした。もう一度行ってください。
- `llm_unavailable`: AI を呼べませんでした。
- `llm_failed`: AI が途中で止まりました。
- `llm_timeout`: AI の返事が、時間の中に来ませんでした。
- `llm_no_json`: AI の返事が読めませんでした。もう一度行ってください。
- `llm_bad_json`: AI の返事が読めませんでした。もう一度行ってください。

### `evidence.fetch`

境界の案に当たる実装を、コード解析から探して証拠に残す。段は `human`。行う前に確かめる。使うパーツ: `boundary-list`

今の口: `POST /api/projects/:project/ux-design/scenarios/:scenario/proposals/:id/anatomia-evidence`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `query` | 文字、8000 文字まで | 必須 | 入力欄「探す言葉」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `scenario` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `id` | 文字、40 文字まで | 必須 | `{id}` |
| `expectedProposalRevision` | 整数 | 必須 | `{revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_boundary_proposal_not_found`: この境界の案は見つかりません。
- `ux_boundary_proposal_revision_conflict`: この案は、もう変わっています。読み直してください。
- `anatomia_repo_unset`: コード解析のリポを、まだ決めていません。
- `anatomia_unconfigured`: コード解析のつなぐ先が、サーバに設定されていません。
- `anatomia_unreachable`: コード解析につながりません。
- `anatomia_upstream_failed`: コード解析の側で失敗しました。
- `anatomia_bad_payload`: コード解析の返事が読めませんでした。
- `ux_evidence_already_recorded`: 同じ証拠が、もう残っています。

### `boundaries.decide`

境界の案を、採るか採らないかを理由と一緒に決める。決め直せない。段は `human`。行う前に確かめる。使うパーツ: `boundary-list`

今の口: `POST /api/projects/:project/ux-design/scenarios/:scenario/proposals/:id/decisions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `rationale` | 文字、8000 文字まで | 必須 | 入力欄「そう決めた訳」、入力欄「却下する訳」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `scenario` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `id` | 文字、40 文字まで | 必須 | `{id}` |
| `expected_proposal_revision` | 整数 | 必須 | `{revision}` |
| `action` | `accept` `reject` `revise` `split` `merge` | 必須 | `accept`、`reject` |
| `result_boundaries` | 並び | 任意 | `[{"name":"{name}","responsibility":"{purpose}","classification":"{classification}","in_scope":"{inScope}","out_of_scope":"{outOfScope}","rules":"{businessRules}","interactions":"{collaborations}","use_case_ids":"{useCaseIds}"}]` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_boundary_proposal_not_found`: この境界の案は見つかりません。
- `ux_boundary_proposal_revision_conflict`: この案は、もう変わっています。読み直してください。
- `ux_analysis_stale`: 案を作った後に、シナリオが変わりました。案を作り直してください。
- `decision_boundary_reference_mismatch`: 境界の名前が重なっているか、使う場面が合いません。
- `ux_boundary_already_decided`: この案は、もう決まっています。

採る時は、境界を result_boundaries で渡す。空だと断られる (bad_body)。核 (core) の境界が 1 つも無いと、採用しても「外に任せる」になる。

## 移る先

`#boundary`、`#scenario`
