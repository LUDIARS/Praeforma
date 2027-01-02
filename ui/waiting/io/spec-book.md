# 体系 (`spec-book`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

番号とドメインを付けて管理する仕様です。

開く所: `#spec-book`

受け取る値 (`#spec-book?名前=値`): `project`

必須パーツ:

- `spec-new`: 決まった仕様を、ドメインを付けて体系に加える
- `spec-book-list`: 登録した仕様を分類ごとに見渡す

## 読む

### `domains.list`

ドメインの定義と、つながり、露出するシーン、仕様。段は `read`。使うパーツ: `spec-new`

今の口: `GET /api/projects/:project/domain-definitions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items` | 並び | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].name` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

### `specs.find`

体系の仕様を、計測と契約まで含めて読む。段は `read`。使うパーツ: `spec-book-list`

今の口: `GET /api/projects/:project/specs`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `limit` | 整数 | 任意 | `200` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].category` | `behavior` `appearance` `data` `interaction` | 必ず |
| `items[].code` | 文字 | 必ず |
| `items[].description` | 文字 (空あり) | 必ず |
| `items[].group` | 形の決まらない値 | 無い時がある |
| `items[].id` | 文字 | 必ず |
| `items[].priority` | `must` `should` `could` `wont` | 必ず |
| `items[].size` | 形の決まらない値 | 無い時がある |
| `items[].status` | `draft` `review` `approved` `obsolete` | 必ず |
| `items[].title` | 文字 | 必ず |
| `items[].updatedAt` | ISO 8601 の時刻 | 必ず |
| `items[].version` | 整数 | 必ず |
| `total` | 整数 | 必ず |

1 件も無い時: 「体系の仕様はまだありません。断片がまとまったら、体系へ整理します。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

## 行う

### `specs.create`

体系の仕様を下書きで登録する。ドメインを 1 つ以上付ける。段は `write`。使うパーツ: `spec-new`

今の口: `POST /api/projects/:project/specs`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `code` | 文字、100 文字まで | 必須 | 入力欄「仕様の番号」 |
| `title` | 文字、200 文字まで | 必須 | 入力欄「題名」 |
| `description` | 文字、20000 文字まで | 任意 | 入力欄「説明」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `targets` | 並び | 必須 | `[{"kind":"domain","ref_id":"{$state.domain}"}]` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `domain_required`: ドメインを 1 つ以上選んでください。
- `domain_not_available`: 選んだドメインは、もう使えません。
- `spec_code_exists`: その番号は、もう使われています。
- `target_duplicated`: 同じ相手を 2 回選んでいます。

## 移る先

`#project`、`#spec-terms`
