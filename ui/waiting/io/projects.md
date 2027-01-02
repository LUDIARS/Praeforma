# プロジェクト (`projects`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

企画と仕様を持つプロジェクトです。

開く所: `#projects`、メニューにある

必須パーツ:

- `project-finder`: 仕事をするプロジェクトを、名前やチームから見つけて開く

## 読む

### `projects.find`

見てよいプロジェクトを、言葉とチームで探す。git の更新が新しい順。段は `read`。使うパーツ: `project-finder`

今の口: `GET /api/projects`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `q` | 文字、200 文字まで | 任意 | `{$state.q}` |
| `team` | 文字、200 文字まで | 任意 | `{$state.team}` |
| `limit` | 整数 | 任意 | `{$state.limit\|num}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].description` | 文字 (空あり) | 必ず |
| `items[].gitUpdatedAt` | ISO 8601 の時刻 (空あり) | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].name` | 文字 | 必ず |
| `items[].orgId` | 文字 | 必ず |
| `items[].platforms` | 文字の並び | 必ず |
| `teams` | 文字の並び | 必ず |
| `total` | 整数 | 必ず |

1 件も無い時: 「当てはまるプロジェクトはありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

## 行う

### `projects.create`

プロジェクトを作る。作った人がオーナーになる。段は `write`。使うパーツ: `project-new`

今の口: `POST /api/projects`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `name` | 文字、200 文字まで | 必須 | 入力欄「プロジェクトの名前」 |
| `org_id` | 文字 | 必須 | 入力欄「チームの番号」 |
| `platforms` | 文字の並び | 任意 | `["web","unity"]` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `project.id` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。

## 移る先

`#project`
