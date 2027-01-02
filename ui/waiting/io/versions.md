# 版と再構築 (`versions`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#versions`

受け取る値 (`#versions?名前=値`): `project`

必須パーツ:

- `version-now`: 今の仕様の版と、リリースの記録を確かめる
- `rebuild-plan`: たまった断片を、確かめてから仕様へ反映する
- `version-log`: いつ何が変わって今の仕様になったかをたどる

## 読む

### `versions.list`

仕様の版と、版が上がった記録。20 件ずつ。段は `read`。使うパーツ: `version-log`、`version-now`

今の口: `GET /api/projects/:project/spec-versions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `offset` | 整数 | 任意 | `{$state.from\|num}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `hasMore` | 真偽 | 必ず |
| `head.revision` | 整数 | 必ず |
| `logs[].created_at` | ISO 8601 の時刻 | 必ず |
| `logs[].id` | 文字 | 必ず |
| `logs[].kind` | `fragment-added` `spec-added` `reconstruction` `release` | 必ず |
| `logs[].payload.after` | 組 | 無い時がある |
| `logs[].payload.after.content` | 文字 | 無い時がある |
| `logs[].payload.after.title` | 文字 | 無い時がある |
| `logs[].payload.changes` | 並び | 無い時がある |
| `logs[].payload.changes[].after.description` | 文字 | 無い時がある |
| `logs[].payload.changes[].after.rationale` | 文字 | 無い時がある |
| `logs[].payload.changes[].after.title` | 文字 | 無い時がある |
| `logs[].payload.changes[].before` | 組 (空あり) | 無い時がある |
| `logs[].payload.changes[].before.description` | 文字 (空あり) | 無い時がある |
| `logs[].payload.changes[].before.title` | 文字 | 無い時がある |
| `logs[].payload.changes[].fragments` | 並び | 無い時がある |
| `logs[].payload.changes[].id` | 文字 | 無い時がある |
| `logs[].payload.deferred` | 並び | 無い時がある |
| `logs[].payload.deferred[].fragmentId` | 文字 | 無い時がある |
| `logs[].payload.deferred[].reason` | 文字 | 無い時がある |
| `logs[].payload.note` | 文字 | 無い時がある |
| `logs[].payload.rejected` | 並び | 無い時がある |
| `logs[].payload.rejected[].content` | 文字 (空あり) | 無い時がある |
| `logs[].payload.rejected[].fragmentId` | 文字 | 無い時がある |
| `logs[].payload.rejected[].reason` | 文字 | 無い時がある |
| `logs[].version` | 文字 | 必ず |
| `version` | 文字 | 必ず |

1 件も無い時: 「記録はありません。入れる前の仕様は、版 0.0.0 から始まった物として扱います。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_page`: 続きの場所が正しくありません。

### `rebuilds.pending`

まだ反映していない、体系化の案。スプリントを渡すと、そのスプリントの案。段は `read`。使うパーツ: `rebuild-plan`

今の口: `GET /api/projects/:project/spec-versions/reconstructions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `proposal` | 組 (空あり) | 必ず |
| `proposal.id` | 文字 | 無い時がある |
| `proposal.material.domains[].id` | 文字 | 無い時がある |
| `proposal.material.domains[].name` | 文字 | 無い時がある |
| `proposal.material.fragments[].content` | 文字 | 無い時がある |
| `proposal.material.fragments[].id` | 文字 | 無い時がある |
| `proposal.material.specs[].code` | 文字 | 無い時がある |
| `proposal.material.specs[].description` | 文字 (空あり) | 無い時がある |
| `proposal.material.specs[].id` | 文字 | 無い時がある |
| `proposal.material.specs[].title` | 文字 | 無い時がある |
| `proposal.plan.changes` | 並び | 無い時がある |
| `proposal.plan.changes[].contracts` | 並び | 無い時がある |
| `proposal.plan.changes[].contracts[].condition` | 文字 | 無い時がある |
| `proposal.plan.changes[].contracts[].id` | 文字 | 無い時がある |
| `proposal.plan.changes[].contracts[].reward.content` | 文字 | 無い時がある |
| `proposal.plan.changes[].description` | 文字 | 無い時がある |
| `proposal.plan.changes[].domainId` | 文字 | 無い時がある |
| `proposal.plan.changes[].fragmentIds` | 文字の並び | 無い時がある |
| `proposal.plan.changes[].measurements` | 並び | 無い時がある |
| `proposal.plan.changes[].measurements[].id` | 文字 | 無い時がある |
| `proposal.plan.changes[].measurements[].metric` | 文字 | 無い時がある |
| `proposal.plan.changes[].measurements[].target` | 文字 | 無い時がある |
| `proposal.plan.changes[].measurements[].unit` | 文字 | 無い時がある |
| `proposal.plan.changes[].rationale` | 文字 | 無い時がある |
| `proposal.plan.changes[].specId` | 文字 (空あり) | 無い時がある |
| `proposal.plan.changes[].title` | 文字 | 無い時がある |
| `proposal.plan.deferred` | 並び | 無い時がある |
| `proposal.plan.deferred[].fragmentId` | 文字 | 無い時がある |
| `proposal.plan.deferred[].reason` | 文字 | 無い時がある |
| `proposal.plan.rejected` | 並び | 無い時がある |
| `proposal.plan.rejected[].fragmentId` | 文字 | 無い時がある |
| `proposal.plan.rejected[].reason` | 文字 | 無い時がある |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `sprint_not_found`: このスプリントは見つかりません。

オーナーとプランナーだけが読める。

## 行う

### `versions.release`

今の仕様をリリースとして記録し、いちばん上の版を 1 つ上げる。配布はしない。段は `human`。行う前に確かめる。使うパーツ: `version-now`

今の口: `POST /api/projects/:project/spec-versions/releases`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `note` | 文字、2000 文字まで | 必須 | 入力欄「リリースの中身」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.log.head.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `release_note_required`: リリースの中身を書いてください。
- `spec_version_conflict`: ほかの人が先に仕様を変えました。新しい中身を確かめてから、もう一度行ってください。

### `rebuilds.make`

未整理の断片から、体系化の案を AI に作らせる。まだ反映はしない。段は `human`。行う前に確かめる。使うパーツ: `rebuild-plan`

今の口: `POST /api/projects/:project/spec-versions/reconstructions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `sprint_not_found`: このスプリントは見つかりません。
- `invalid_reconstruction_scope`: スプリントの指し方が正しくありません。
- `reconstruction_busy`: 別の案を作っている途中です。終わってから行ってください。
- `reconstruction_material_too_large`: 断片か仕様が多すぎます。スプリントに分けてください。
- `no_pending_fragments`: 整理していない断片がありません。
- `domain_required`: ドメインを 1 つ以上選んでください。
- `invalid_reconstruction_response`: AI の返事が使えませんでした。もう一度作ってください。

AI の側の断りの語は、頼み方で頭に付く語が変わるので、ここには書き切れていない。

### `rebuilds.confirm`

体系化の案を、そのまま仕様へ反映する。版が上がり、断片は整理済みになる。段は `human`。行う前に確かめる。使うパーツ: `rebuild-plan`

今の口: `POST /api/projects/:project/spec-versions/reconstructions/:id/confirm`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$reads.now.proposal.id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `reconstruction_not_found`: この案は見つかりません。
- `reconstruction_already_confirmed`: この案は、もう反映されています。
- `reconstruction_source_changed`: 案を作った後に、断片か仕様が変わりました。案を作り直してください。
- `reconstruction_no_changes`: 反映する変更がありません。
- `spec_version_conflict`: ほかの人が先に仕様を変えました。新しい中身を確かめてから、もう一度行ってください。

## 移る先

`#domain-ideas`、`#project`
