# ブランチの設計データ (`branches`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#branches`

受け取る値 (`#branches?名前=値`): `project`

必須パーツ:

- `branch-list`: 作業中のブランチが、今の設計とずれていないかを見つける

## 読む

### `branches.list`

各ブランチにある設計データの写しと、いまの設計データの違い。段は `read`。使うパーツ: `branch-list`

今の口: `GET /api/projects/:project/branch-snapshot/branches`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].branchSpecVersion` | 文字 (空あり) | 必ず |
| `items[].commit` | 文字 | 必ず |
| `items[].files` | 並び | 必ず |
| `items[].files[].path` | 文字 | 必ず |
| `items[].files[].status` | `same` `changed` `missing_in_branch` `only_in_branch` | 必ず |
| `items[].name` | 文字 | 必ず |
| `items[].state` | `none` `invalid` `same` `differs` | 必ず |
| `items[].updatedAt` | ISO 8601 の時刻 | 必ず |
| `repoDir` | 文字 | 必ず |

1 件も無い時: 「ブランチがありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `repo_dir_not_found`: このプロジェクトのリポが見つかりません。フォルダの名前を設定してください。

## 移る先

`#aim`、`#project`
