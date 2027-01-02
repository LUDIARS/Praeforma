# ダッシュボード (`project`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#project`

受け取る値 (`#project?名前=値`): `project`

必須パーツ:

- `waiting`: 今、手を付ける物があるかを先に知る
- `events`: 最近だれが何を変えたかを追う

## 読む

### `projects.show`

プロジェクト 1 つ。段は `read`。使うパーツ: `project-head`

今の口: `GET /api/projects/:project`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `project.description` | 文字 (空あり) | 必ず |
| `project.name` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。

### `todos.fragments`

まだ体系に入れていない断片の数。段は `read`。使うパーツ: `waiting`

今の口: `GET /api/projects/:project/spec-fragments/cleanup-todo`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canReconstruct` | 真偽 | 必ず |
| `pendingCount` | 整数 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

### `revisions.list`

動いている画面から送られた指摘。新しい順。段は `read`。使うパーツ: `waiting`

今の口: `GET /api/projects/:project/revision-tasks`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `status` | `open` `in_progress` `resolved` `rejected` | 任意 | `open` |
| `limit` | 整数 | 任意 | `1` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `counts.open` | 整数 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_status`: 状態の値が正しくありません。
- `invalid_page`: 続きの場所が正しくありません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

### `events.list`

最近の出来事。新しい順。段は `read`。使うパーツ: `events`

今の口: `GET /api/projects/:project/events`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].actor` | 文字 (空あり) | 必ず |
| `items[].at` | ISO 8601 の時刻 | 必ず |
| `items[].detail` | 文字 (空あり) | 必ず |
| `items[].group` | 形の決まらない値 | 無い時がある |
| `items[].id` | 文字 | 必ず |
| `items[].kind` | `fragment` `systematize` `scene` `transition` `spec` `actor` | 必ず |
| `items[].target.id` | 文字 | 無い時がある |
| `items[].target.kind` | `fragment` `spec` `layout` `transition` `object` | 無い時がある |
| `items[].title` | 文字 | 必ず |

1 件も無い時: 「まだ出来事はありません。断片を足すと、ここに出ます。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `invalid_limit`: 件数の決め方が正しくありません。

## 移る先

`#about`、`#actors`、`#aim`、`#constraints`、`#data`、`#domains`、`#exports`、`#flow`、`#fragments`、`#handoff`、`#layouts`、`#manuals`、`#map`、`#review`、`#revisions`、`#scenarios`、`#sheets`、`#spec-book`、`#spec-map`、`#sprints`、`#studio`、`#talk`、`#versions`、`#visuals`、`/projects/{$props.project}/layouts/{target.id}`
