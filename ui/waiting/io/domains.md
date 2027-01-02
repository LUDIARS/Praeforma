# ドメイン (`domains`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

コアドメインは企画の核、ビジネスドメインはそれを支える仕事のまとまりです。

開く所: `#domains`

受け取る値 (`#domains?名前=値`): `project`

必須パーツ:

- `domain-list`: 企画の核と、それを支える仕事の分け方を見渡す

## 読む

### `domains.list`

ドメインの定義と、つながり、露出するシーン、仕様。段は `read`。使うパーツ: `domain-list`、`domain-new`

今の口: `GET /api/projects/:project/domain-definitions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items` | 並び | 必ず |
| `items[].definitionKind` | `core` `business` (空あり) | 必ず |
| `items[].definitionSceneIds` | 文字の並び | 必ず |
| `items[].definitionValue` | 文字 | 必ず |
| `items[].description` | 文字 (空あり) | 必ず |
| `items[].group` | 形の決まらない値 | 無い時がある |
| `items[].id` | 文字 | 必ず |
| `items[].name` | 文字 | 必ず |
| `items[].parentId` | 文字 (空あり) | 必ず |
| `items[].size` | 形の決まらない値 | 無い時がある |
| `memberships` | 並び | 必ず |
| `memberships[].businessId` | 文字 | 必ず |
| `memberships[].coreId` | 文字 | 必ず |

1 件も無い時: 「ドメインはまだありません。」、「まだ所属していません。」、「下のドメインはありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 行う

### `domains.create`

ドメインを登録する。段は `write`。使うパーツ: `domain-new`

今の口: `POST /api/projects/:project/domains`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `name` | 文字、200 文字まで | 必須 | 入力欄「名前」 |
| `description` | 文字、2000 文字まで | 任意 | 入力欄「説明」 |
| `parent_id` | 文字 (空あり) | 任意 | 入力欄「上のドメイン」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `domain.id` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `domain_required`: ドメインを 1 つ以上選んでください。
- `domain_not_available`: 選んだドメインは、もう使えません。
- `domain_name_exists`: 同じ名前のドメインがあります。

## 移る先

`#code-domains`、`#domain`、`#domain-ideas`、`#project`
