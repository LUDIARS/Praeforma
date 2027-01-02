# シーンの登録 (`layouts`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#layouts`

受け取る値 (`#layouts?名前=値`): `project`

必須パーツ:

- `layout-list`: 企画に要る画面や場面を、名前を付けて並べる

## 読む

### `layouts.list`

登録したシーン。段は `read`。使うパーツ: `layout-list`

今の口: `GET /api/projects/:project/layouts`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].description` | 文字 (空あり) | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].isDefault` | 真偽 | 必ず |
| `items[].kind` | `world-3d` `world-2d` `ui-2d` | 必ず |
| `items[].name` | 文字 | 必ず |

1 件も無い時: 「シーンはまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。

### `layouts.proposals`

コード解析で見つかったシーンの候補。段は `read`。使うパーツ: `layout-ideas`

今の口: `GET /api/projects/:project/anatomia/scene-proposals`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `proposals[].description` | 文字 (空あり) | 必ず |
| `proposals[].evidence` | 組 (空あり) | 必ず |
| `proposals[].evidence.path` | 文字 | 無い時がある |
| `proposals[].evidence.reason` | 文字 | 無い時がある |
| `proposals[].evidence.start_line` | 整数 (空あり) | 無い時がある |
| `proposals[].kind` | 文字 | 必ず |
| `proposals[].label` | 文字 | 必ず |
| `proposals[].origin` | 文字 | 必ず |
| `proposals[].registered_layout_id` | 文字 (空あり) | 必ず |
| `proposals[].scene_id` | 文字 | 必ず |
| `proposals[].suggested_kind` | `world-3d` `world-2d` `ui-2d` | 必ず |
| `stale` | 真偽 | 必ず |
| `stale_reasons` | 文字の並び | 必ず |

1 件も無い時: 「コードの中に、シーンは見つかりませんでした。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `anatomia_repo_unset`: コード解析のリポを、まだ決めていません。
- `bad_anatomia_repo`: コード解析のリポの名前が正しくありません。
- `anatomia_project_not_found`: コード解析の側に、このリポがありません。
- `anatomia_unconfigured`: コード解析のつなぐ先が、サーバに設定されていません。
- `anatomia_unreachable`: コード解析につながりません。
- `anatomia_failed`: コード解析から読めませんでした。
- `anatomia_bad_payload`: コード解析の返事が読めませんでした。

## 行う

### `layouts.create`

シーンを登録する。解析で見つけた候補から登録する時は、その番号も渡す。段は `write`。使うパーツ: `layout-ideas`、`layout-list`

今の口: `POST /api/projects/:project/layouts`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `name` | 文字、200 文字まで | 必須 | 入力欄「名前」 |
| `kind` | `world-3d` `world-2d` `ui-2d` | 任意 | 入力欄「種類」 |
| `description` | 文字、2000 文字まで | 任意 | 入力欄「説明」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `anatomia_scene_id` | 文字、200 文字まで | 任意 | `{scene_id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `anatomia_scene_already_registered`: このシーンは、もう登録されています。

## 移る先

`#flow`、`#map`、`#project`、`/projects/{$props.project}/layouts/{id}`
