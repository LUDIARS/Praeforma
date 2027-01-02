# スプリント (`sprints`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

断片をまとめて実装を確かめ、まとまった物だけを体系へ整理します。

開く所: `#sprints`

受け取る値 (`#sprints?名前=値`): `project`

必須パーツ:

- `sprint-list`: 断片のまとまりごとに、実装の進みを見比べる

## 読む

### `sprints.list`

断片をまとめたスプリント。新しい順に 100 件まで。段は `read`。使うパーツ: `sprint-list`

今の口: `GET /api/projects/:project/spec-sprints`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `items[].counts.implemented` | 整数 | 必ず |
| `items[].counts.reconstructed` | 整数 | 必ず |
| `items[].counts.total` | 整数 | 必ず |
| `items[].goal` | 文字 | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].stage` | `empty` `checking` `ready` `structured` | 必ず |
| `items[].title` | 文字 | 必ず |

1 件も無い時: 「スプリントはありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 行う

### `sprints.create`

スプリントを作る。段は `write`。使うパーツ: `sprint-list`

今の口: `POST /api/projects/:project/spec-sprints`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `title` | 文字、200 文字まで | 必須 | 入力欄「名前」 |
| `goal` | 文字、2000 文字まで | 任意 | 入力欄「ねらい」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_sprint`: スプリントの名前を書いてください。
- `fragment_not_found`: この断片は見つかりません。
- `fragment_in_other_sprint`: ほかのスプリントに入っている断片があります。
- `spec_version_conflict`: ほかの人が先に仕様を変えました。新しい中身を確かめてから、もう一度行ってください。

## 移る先

`#project`、`#sprint`
