# 画像 (`visual`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#visual`

受け取る値 (`#visual?名前=値`): `project`、`id`

必須パーツ:

- `visual-body`: 画像を大きく見て、名前と一押しを決める

## 読む

### `visuals.show`

画像 1 枚。画像そのものも入る。段は `read`。使うパーツ: `visual-body`

今の口: `GET /api/projects/:project/visuals/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `visual.createdAt` | ISO 8601 の時刻 | 必ず |
| `visual.dataUrl` | 文字 | 必ず |
| `visual.featured` | 真偽 | 必ず |
| `visual.kind` | `key_visual` `concept_art` `screenshot` | 必ず |
| `visual.label` | 文字 | 必ず |
| `visual.note` | 文字 | 必ず |
| `visual.revision` | 整数 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `visual_not_found`: この画像は見つかりません。

## 行う

### `visuals.update`

画像の名前、種類、メモ、一押しの印を直す。段は `write`。使うパーツ: `visual-body`

今の口: `PUT /api/projects/:project/visuals/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `kind` | `key_visual` `concept_art` `screenshot` | 必須 | 入力欄「種類」 |
| `label` | 文字、60 文字まで | 必須 | 入力欄「名前」 |
| `note` | 文字、1000 文字まで | 任意 | 入力欄「メモ」 |
| `featured` | 真偽 | 必須 | 入力欄「一押し」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.one.visual.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_visual`: 名前は 1 行で 60 文字まで、メモは 1000 文字までです。
- `visual_not_found`: この画像は見つかりません。
- `visual_revision_conflict`: ほかの人が先にこの画像を変えました。新しい中身を確かめてください。

### `visuals.remove`

画像を消す。企画概要書の前の版で使った物は、その版のために残る。段は `human`。行う前に確かめる。使うパーツ: `visual-body`

今の口: `DELETE /api/projects/:project/visuals/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.one.visual.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `visual_not_found`: この画像は見つかりません。
- `visual_revision_conflict`: ほかの人が先にこの画像を変えました。新しい中身を確かめてください。
- `expected_revision_required`: どの版を変えるのかが分かりません。読み直してください。

## 移る先

`#visuals`
