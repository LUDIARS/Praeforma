# アクター (`actors`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

画面やゲームに出てくる人、物、部品です。

開く所: `#actors`

受け取る値 (`#actors?名前=値`): `project`

必須パーツ:

- `actor-list`: 登場する人や物と、どのドメインの物かを確かめる

## 読む

### `actors.list`

アクター。名前の順。段は `read`。使うパーツ: `actor-list`

今の口: `GET /api/projects/:project/objects`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `limit` | 整数 | 任意 | `200` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].description` | 文字 (空あり) | 必ず |
| `items[].domainId` | 文字 | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].label` | 文字 | 必ず |
| `total` | 整数 | 必ず |

1 件も無い時: 「アクターはまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

### `domains.list`

ドメインの定義と、つながり、露出するシーン、仕様。段は `read`。使うパーツ: `actor-list`

今の口: `GET /api/projects/:project/domain-definitions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items` | 並び | 必ず |
| `items[].definitionValue` | 文字 | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].name` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 行う

### `actors.create`

アクターを登録する。段は `write`。使うパーツ: `actor-list`

今の口: `POST /api/projects/:project/objects`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `label` | 文字、200 文字まで | 必須 | 入力欄「名前」 |
| `domain_id` | 文字 | 必須 | 入力欄「ドメイン」 |
| `description` | 文字、4000 文字まで | 任意 | 入力欄「説明」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `domain_required`: ドメインを 1 つ以上選んでください。
- `domain_not_available`: 選んだドメインは、もう使えません。

## 移る先

`#project`
