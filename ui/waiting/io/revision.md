# 指摘の中身 (`revision`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#revision`

受け取る値 (`#revision?名前=値`): `project`、`id`

必須パーツ:

- `revision-head`: 指摘にだれがどう対応したかを決めて残す
- `revision-shots`: どの画面の、どこへの指摘かを見る

## 読む

### `revisions.show`

指摘 1 件と、撮った画面、画面ごとの注釈。段は `read`。使うパーツ: `revision-head`、`revision-shots`

今の口: `GET /api/projects/:project/revision-tasks/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `images` | 並び | 必ず |
| `images[].deletedAt` | ISO 8601 の時刻 (空あり) | 必ず |
| `images[].shotId` | 文字 | 必ず |
| `payload.annotations` | 並び | 必ず |
| `payload.annotations[].id` | 文字 | 必ず |
| `payload.annotations[].kind` | `select` `pen` `layout` | 必ず |
| `payload.annotations[].note` | 文字 | 必ず |
| `payload.annotations[].shotId` | 文字 | 必ず |
| `payload.annotations[].target` | 組 | 無い時がある |
| `payload.annotations[].target.attrs` | 形の決まらない値 | 無い時がある |
| `payload.annotations[].target.id` | 文字 | 無い時がある |
| `payload.annotations[].target.label` | 文字 | 無い時がある |
| `payload.annotations[].target.path` | 文字 | 無い時がある |
| `payload.shots[]` | 組 | 必ず |
| `payload.shots[].id` | 文字 | 必ず |
| `payload.shots[].paused` | 真偽 | 無い時がある |
| `payload.shots[].scene.frameId` | 文字 | 無い時がある |
| `payload.shots[].scene.layoutId` | 文字 | 無い時がある |
| `payload.shots[].scene.name` | 文字 | 無い時がある |
| `payload.shots[].viewport.height` | 整数 | 必ず |
| `payload.shots[].viewport.width` | 整数 | 必ず |
| `task.app.build` | 文字 | 無い時がある |
| `task.app.name` | 文字 | 必ず |
| `task.app.platform` | 文字 | 必ず |
| `task.assignee` | 文字 (空あり) | 必ず |
| `task.createdAt` | ISO 8601 の時刻 | 必ず |
| `task.externalRef` | 文字 (空あり) | 必ず |
| `task.fragmentId` | 文字 (空あり) | 必ず |
| `task.resolutionNote` | 文字 | 必ず |
| `task.resolvedAt` | ISO 8601 の時刻 (空あり) | 必ず |
| `task.revision` | 整数 | 必ず |
| `task.status` | `open` `in_progress` `resolved` `rejected` | 必ず |
| `task.title` | 文字 | 必ず |

1 件も無い時: 「撮った画面はありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `revision_task_not_found`: この指摘は見つかりません。

### `revisions.moves`

指摘のうち、部品を動かす物。動かす前と後、シーンに反映できるか。段は `read`。使うパーツ: `revision-moves`

**Praeforma (C++) に、まだ口が無い。** 今の口は、反映できるかを注釈の番号を名前にした組で返し、差も画面が計算している。並びにして返す。 想定する口: `GET /api/projects/:project/revision-tasks/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canApply` | 真偽 | 必ず |
| `items[].annotation` | 文字 | 必ず |
| `items[].appliedAt` | ISO 8601 の時刻 (空あり) | 必ず |
| `items[].difference` | 文字 | 必ず |
| `items[].from` | 文字 | 必ず |
| `items[].label` | 文字 | 必ず |
| `items[].sceneRevision` | 整数 (空あり) | 必ず |
| `items[].state` | `ready` `applied` `blocked` | 必ず |
| `items[].to` | 文字 | 必ず |
| `items[].why` | 文字 (空あり) | 必ず |
| `revision` | 整数 | 必ず |

1 件も無い時: 「部品を動かす指摘はありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `revision_task_not_found`: この指摘は見つかりません。

## 行う

### `revisions.update`

指摘の状態、担当、外の番号、対応の覚えを変える。段は `write`。行う前に確かめる。使うパーツ: `revision-head`

今の口: `PATCH /api/projects/:project/revision-tasks/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.one.task.revision}` |
| `status` | `open` `in_progress` `resolved` `rejected` | 任意 | `in_progress`、`resolved`、`rejected`、`open` |
| `assignee` | 文字 (空あり) | 任意 | 入力欄「担当」 |
| `externalRef` | 文字 (空あり) | 任意 | 入力欄「外の番号」 |
| `resolutionNote` | 文字、4000 文字まで | 任意 | 入力欄「対応の覚え」 |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `revision_task_not_found`: この指摘は見つかりません。
- `revision_task_revision_conflict`: ほかの人が先にこの指摘を変えました。新しい中身を確かめてください。
- `revision_task_invalid_transition`: 今の状態からは、その状態にできません。

### `revisions.erase`

撮った画面の画像を消す。指摘の文は残る。段は `human`。行う前に確かめる。使うパーツ: `revision-shots`

今の口: `DELETE /api/projects/:project/revision-tasks/:id/images/:shot`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `shot` | 文字、64 文字まで | 必須 | `{shotId}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `revision_task_not_found`: この指摘は見つかりません。
- `revision_task_image_not_found`: この画像は見つかりません。

### `revisions.apply`

指摘で動かした先を、シーンの部品の位置にする。段は `human`。行う前に確かめる。使うパーツ: `revision-moves`

今の口: `POST /api/projects/:project/revision-tasks/:id/annotations/:annotation/apply-to-scene`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `annotation` | 文字、64 文字まで | 必須 | `{annotation}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.moves.revision}` |
| `expectedSceneRevision` | 整数 | 必須 | `{sceneRevision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `revision_task_not_found`: この指摘は見つかりません。
- `revision_annotation_not_found`: この注釈は見つかりません。
- `revision_annotation_not_layout`: 部品を動かす指摘ではありません。
- `revision_layout_not_linked`: シーンの部品と結び付いていません。
- `revision_layout_aspect_mismatch`: 撮った画面とシーンの縦横の比が違います。
- `revision_layout_already_applied`: もうシーンに反映しています。
- `revision_task_revision_conflict`: ほかの人が先にこの指摘を変えました。新しい中身を確かめてください。
- `scene_revision_conflict`: シーンが先に変わりました。読み直してください。
- `invalid_scene`: 動かした後のシーンが、保存の決まりに合いません。

## 移る先

`#revisions`
