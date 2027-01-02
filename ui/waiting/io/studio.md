# 要件定義 (`studio`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

ドメインかシーンを選び、AI の助けで仕様を具体にし、関わるコードまでたどります。

開く所: `#studio`

受け取る値 (`#studio?名前=値`): `project`

必須パーツ:

- `studio-start`: 仕様を決める相手を選ぶ、無ければ作る

## 読む

### `domains.list`

ドメインの定義と、つながり、露出するシーン、仕様。段は `read`。使うパーツ: `studio-start`

今の口: `GET /api/projects/:project/domain-definitions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].definitionValue` | 文字 | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].name` | 文字 | 必ず |

1 件も無い時: 「ドメインはまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

### `layouts.list`

登録したシーン。段は `read`。使うパーツ: `studio-start`

今の口: `GET /api/projects/:project/layouts`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].id` | 文字 | 必ず |
| `items[].name` | 文字 | 必ず |

1 件も無い時: 「シーンはまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。

## 行う

### `domains.create`

ドメインを登録する。段は `write`。使うパーツ: `studio-ingest`、`studio-start`

今の口: `POST /api/projects/:project/domains`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `name` | 文字、200 文字まで | 必須 | 入力欄「ドメインの名前」、`{name}` |
| `description` | 文字、2000 文字まで | 任意 | 入力欄「説明」、`{description}` |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `domain.id` | 文字 | 必ず |
| `domain.name` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `domain_required`: ドメインを 1 つ以上選んでください。
- `domain_not_available`: 選んだドメインは、もう使えません。
- `domain_name_exists`: 同じ名前のドメインがあります。

### `layouts.create`

シーンを登録する。解析で見つけた候補から登録する時は、その番号も渡す。段は `write`。使うパーツ: `studio-ingest`、`studio-start`

今の口: `POST /api/projects/:project/layouts`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `name` | 文字、200 文字まで | 必須 | 入力欄「シーンの名前」、`{name}` |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `layout.id` | 文字 | 必ず |
| `layout.name` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `anatomia_scene_already_registered`: このシーンは、もう登録されています。

### `studio.ingest`

資料の文から、ドメインとシーンの下書きを AI に作らせる。まだ登録はしない。段は `human`。行う前に確かめる。使うパーツ: `studio-ingest`

今の口: `POST /api/projects/:project/studio/ingest`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `material` | 文字、50000 文字まで | 必須 | 入力欄「資料の文」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `kind` | `spec-doc` `screen-list` `anatomia-result` `other` | 任意 | `spec-doc` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `proposal.domains[].description` | 文字 | 必ず |
| `proposal.domains[].name` | 文字 | 必ず |
| `proposal.scenes[].description` | 文字 | 必ず |
| `proposal.scenes[].name` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `llm_unavailable`: AI を呼べませんでした。
- `llm_failed`: AI が途中で止まりました。
- `llm_timeout`: AI の返事が、時間の中に来ませんでした。
- `llm_no_json`: AI の返事が読めませんでした。もう一度行ってください。
- `llm_bad_json`: AI の返事が読めませんでした。もう一度行ってください。

## 移る先

`#project`、`#studio-target`
