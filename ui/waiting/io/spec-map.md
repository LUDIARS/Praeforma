# 仕様のまとまり (`spec-map`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#spec-map`

受け取る値 (`#spec-map?名前=値`): `project`

必須パーツ:

- `spec-groups`: 仕様の偏りと抜けを、状態や優先度のまとまりで見つける

## 読む

### `specs.find`

体系の仕様を、計測と契約まで含めて読む。段は `read`。使うパーツ: `spec-groups`

今の口: `GET /api/projects/:project/specs`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `limit` | 整数 | 任意 | `200` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].category` | `behavior` `appearance` `data` `interaction` | 必ず |
| `items[].code` | 文字 | 必ず |
| `items[].group` | 形の決まらない値 | 無い時がある |
| `items[].id` | 文字 | 必ず |
| `items[].priority` | `must` `should` `could` `wont` | 必ず |
| `items[].size` | 形の決まらない値 | 無い時がある |
| `items[].status` | `draft` `review` `approved` `obsolete` | 必ず |
| `items[].title` | 文字 | 必ず |
| `items[].version` | 整数 | 必ず |
| `total` | 整数 | 必ず |

1 件も無い時: 「当てはまる仕様はありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

## 移る先

`#exports`、`#project`
