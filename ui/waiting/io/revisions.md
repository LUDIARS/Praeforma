# 仕様修正 (`revisions`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

動いているアプリの画面から送られた指摘です。

開く所: `#revisions`

受け取る値 (`#revisions?名前=値`): `project`

必須パーツ:

- `revision-list`: 動いている画面から届いた指摘を、未対応の物から片づける

## 読む

### `revisions.list`

動いている画面から送られた指摘。新しい順。段は `read`。使うパーツ: `revision-list`

今の口: `GET /api/projects/:project/revision-tasks`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `status` | `open` `in_progress` `resolved` `rejected` | 任意 | `{$state.status}` |
| `limit` | 整数 | 任意 | `200` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `counts.in_progress` | 整数 | 必ず |
| `counts.open` | 整数 | 必ず |
| `counts.rejected` | 整数 | 必ず |
| `counts.resolved` | 整数 | 必ず |
| `hasMore` | 真偽 | 必ず |
| `items[].annotationCount` | 整数 | 必ず |
| `items[].assignee` | 文字 (空あり) | 必ず |
| `items[].createdAt` | ISO 8601 の時刻 | 必ず |
| `items[].externalRef` | 文字 (空あり) | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].sceneName` | 文字 (空あり) | 必ず |
| `items[].status` | `open` `in_progress` `resolved` `rejected` | 必ず |
| `items[].title` | 文字 | 必ず |

1 件も無い時: 「当てはまる指摘はありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_status`: 状態の値が正しくありません。
- `invalid_page`: 続きの場所が正しくありません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

## 移る先

`#project`、`#revision`
