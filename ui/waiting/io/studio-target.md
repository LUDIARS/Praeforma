# 仕様を具体にする (`studio-target`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#studio-target`

受け取る値 (`#studio-target?名前=値`): `project`、`kind` (初めは domain)、`id`、`name`

必須パーツ:

- `studio-suggest`: 抜けている仕様を、提案の中から選んで足す
- `code-graph`: 決めた仕様が、今のコードのどこに関わるかを知る

## 読む

### `domains.list`

ドメインの定義と、つながり、露出するシーン、仕様。段は `read`。使うパーツ: `studio-suggest`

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

### `studio.graph`

ドメインかシーンに関わるコードと、そのつながり。段は `read`。使うパーツ: `code-graph`

今の口: `GET /api/projects/:project/studio/graph`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `target_kind` | `domain` `scene` | 必須 | `{$props.kind}` |
| `target_id` | 文字 | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `edges` | 並び | 必ず |
| `edges[].from_node` | 文字 | 必ず |
| `edges[].id` | 文字 | 必ず |
| `edges[].relation` | `calls` `depends` `implements` `related` | 必ず |
| `edges[].to_node` | 文字 | 必ず |
| `latest_run` | 組 (空あり) | 必ず |
| `latest_run.summary` | 文字 (空あり) | 無い時がある |
| `nodes` | 並び | 必ず |
| `nodes[].id` | 文字 | 必ず |
| `nodes[].label` | 文字 | 必ず |
| `nodes[].node_type` | `symbol` `file` `domain` `spec` `external` | 必ず |
| `nodes[].status` | `linked` `candidate` `dismissed` | 必ず |

1 件も無い時: 「まだ見つけていません。」、「ここからのつながりはありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。

## 行う

### `studio.suggest`

ドメインかシーンに要る仕様を、AI に提案させる。まだ登録はしない。段は `human`。行う前に確かめる。使うパーツ: `studio-suggest`

今の口: `POST /api/projects/:project/studio/suggest`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `note` | 文字、4000 文字まで | 任意 | 入力欄「今やりたい事、気を付ける事」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `target_kind` | `domain` `scene` `transition` | 必須 | `{$props.kind}` |
| `target_id` | 文字 | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `requirements[].acceptance` | 並び | 必ず |
| `requirements[].acceptance[].text` | 文字 | 必ず |
| `requirements[].category` | `behavior` `appearance` `data` `interaction` | 必ず |
| `requirements[].description` | 文字 | 必ず |
| `requirements[].postconditions` | 文字の並び | 必ず |
| `requirements[].preconditions` | 文字の並び | 必ず |
| `requirements[].priority` | `must` `should` `could` `wont` | 必ず |
| `requirements[].title` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `project_not_found`: このプロジェクトは見つかりません。
- `target_not_found`: 相手が見つかりません。
- `llm_unavailable`: AI を呼べませんでした。
- `llm_failed`: AI が途中で止まりました。
- `llm_timeout`: AI の返事が、時間の中に来ませんでした。
- `llm_no_json`: AI の返事が読めませんでした。もう一度行ってください。
- `llm_bad_json`: AI の返事が読めませんでした。もう一度行ってください。

### `specs.adopt`

AI が提案した仕様を登録する。番号はサービスが付ける。段は `write`。使うパーツ: `studio-suggest`

**Praeforma (C++) に、まだ口が無い。** 今は、番号を画面が乱数で作り、確かめる条件の形も画面が直して送っている。 想定する口: `POST /api/projects/:project/specs`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `target_kind` | `domain` `scene` | 必須 | `{$props.kind}` |
| `target_id` | 文字 | 必須 | `{$props.id}` |
| `domain` | 文字 | 任意 | `{$state.domain}` |
| `title` | 文字、200 文字まで | 必須 | `{title}` |
| `description` | 文字、20000 文字まで | 任意 | `{description}` |
| `priority` | `must` `should` `could` `wont` | 任意 | `{priority}` |
| `category` | `behavior` `appearance` `data` `interaction` | 任意 | `{category}` |
| `preconditions` | 文字の並び | 任意 | `{preconditions}` |
| `postconditions` | 文字の並び | 任意 | `{postconditions}` |
| `acceptance` | 並び | 任意 | `{acceptance}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `domain_required`: ドメインを 1 つ以上選んでください。
- `domain_not_available`: 選んだドメインは、もう使えません。

### `studio.search`

コード解析に、関わるコードを探させる。前に見つけた物は入れ替わる。段は `human`。行う前に確かめる。使うパーツ: `code-graph`

今の口: `POST /api/projects/:project/studio/anatomia-link`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `query` | 文字、2000 文字まで | 任意 | 入力欄「探す言葉」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `target_kind` | `domain` `scene` `transition` | 必須 | `{$props.kind}` |
| `target_id` | 文字 | 必須 | `{$props.id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `project_not_found`: このプロジェクトは見つかりません。
- `target_not_found`: 相手が見つかりません。
- `anatomia_repo_unset`: コード解析のリポを、まだ決めていません。
- `anatomia_unconfigured`: コード解析のつなぐ先が、サーバに設定されていません。
- `anatomia_unreachable`: コード解析につながりません。
- `anatomia_upstream_failed`: コード解析の側で失敗しました。
- `anatomia_bad_payload`: コード解析の返事が読めませんでした。

### `studio.mark`

見つけたコードを、関わる物にするか、外す。段は `write`。使うパーツ: `code-graph`

今の口: `PATCH /api/projects/:project/studio/graph/nodes/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{id}` |
| `status` | `linked` `candidate` `dismissed` | 必須 | `linked`、`dismissed` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。

### `studio.forget`

見つけたコードを、図から消す。段は `human`。行う前に確かめる。使うパーツ: `code-graph`

今の口: `DELETE /api/projects/:project/studio/graph/nodes/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。

## 移る先

`#spec-book`、`#studio`
