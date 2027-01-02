# ドメインの中身 (`domain`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#domain`

受け取る値 (`#domain?名前=値`): `project`、`id`

必須パーツ:

- `domain-define`: 何の価値を出すまとまりかと、見せるシーンを決める
- `domain-specs`: このまとまりに属する仕様をつなぐ

## 読む

### `domains.list`

ドメインの定義と、つながり、露出するシーン、仕様。段は `read`。使うパーツ: `domain-define`、`domain-specs`

今の口: `GET /api/projects/:project/domain-definitions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items` | 並び | 必ず |
| `items[].anatomiaDomain` | 文字 (空あり) | 必ず |
| `items[].definitionKind` | `core` `business` (空あり) | 必ず |
| `items[].definitionRevision` | 整数 | 必ず |
| `items[].definitionSceneIds` | 文字の並び | 必ず |
| `items[].definitionValue` | 文字 | 必ず |
| `items[].description` | 文字 (空あり) | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].name` | 文字 | 必ず |
| `links[].domainId` | 文字 | 必ず |
| `links[].specId` | 文字 | 必ず |
| `requirements` | 並び | 必ず |
| `requirements[].code` | 文字 | 必ず |
| `requirements[].id` | 文字 | 必ず |
| `requirements[].title` | 文字 | 必ず |
| `scenes` | 並び | 必ず |
| `scenes[].id` | 文字 | 必ず |
| `scenes[].name` | 文字 | 必ず |

1 件も無い時: 「このドメインは見つかりません。」、「まだ選んでいません。コアドメインの価値は、どこかのシーンで見えるようにします。」、「つないだ仕様はありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 行う

### `domains.define`

ドメインの分類、価値、露出するシーン、コード側のドメインを決める。段は `write`。使うパーツ: `domain-define`

今の口: `PUT /api/projects/:project/domain-definitions/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `kind` | `core` `business` | 必須 | 入力欄「分類」 |
| `value` | 文字、4000 文字まで | 必須 | 入力欄「出す価値」 |
| `sceneIds` | 文字の並び | 必須 | 入力欄「露出するシーン」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{id}` |
| `anatomiaDomain` | 文字 (空あり) | 必須 | `{anatomiaDomain}` |
| `expectedRevision` | 整数 | 必須 | `{definitionRevision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `domain_not_found`: このドメインは見つかりません。
- `domain_definition_revision_conflict`: ほかの人が先にこのドメインを変えました。新しい中身を確かめてください。
- `domain_definition_changed_or_scene_unavailable`: ドメインかシーンが、途中で変わりました。読み直してください。
- `scene_not_available`: 選んだシーンは、もうありません。
- `define_domain_before_anatomia_link`: 先に、ドメインの分類と価値を決めてください。
- `anatomia_repo_unset`: コード解析のリポを、まだ決めていません。
- `anatomia_domain_not_found`: コードの側に、そのドメインがありません。
- `anatomia_unconfigured`: コード解析のつなぐ先が、サーバに設定されていません。
- `anatomia_unreachable`: コード解析につながりません。
- `anatomia_failed`: コード解析から読めませんでした。

### `domains.assign`

ビジネスドメインを、コアドメインに所属させる。100 件まで。段は `write`。使うパーツ: `domain-define`

今の口: `POST /api/projects/:project/domain-definitions/:id/business-domains`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `businessIds` | 文字の並び | 必須 | 入力欄「足すビジネスドメイン」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `business_selection_required`: 足すビジネスドメインを選んでください。100 件までです。
- `project_not_found`: このプロジェクトは見つかりません。
- `business_domain_not_available`: コアドメインには、ビジネスドメインだけを所属させられます。選び直してください。
- `domain_relation_cycle`: ドメインのつながりが輪になります。

### `domains.link`

仕様とドメインをつなぐか、外す。段は `write`。使うパーツ: `domain-specs`

今の口: `PUT /api/projects/:project/domain-definitions/:id/requirements/:spec`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `spec` | 文字、40 文字まで | 必須 | `{id}`、入力欄「仕様」 |
| `linked` | 真偽 | 必須 | `false`、`true` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `linked_boolean_required`: つなぐか外すかが分かりません。
- `domain_or_requirement_not_found`: ドメインか仕様が見つかりません。
- `define_domain_before_requirement_link`: 先に、ドメインの分類と価値を決めてください。

## 移る先

`#code-domains`、`#domains`
