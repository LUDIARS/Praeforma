# 画面と遷移 (`flow`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

画面に部品を仮に置き、行き先を付けて、会話で仕様を育てます。

開く所: `#flow`

受け取る値 (`#flow?名前=値`): `project`

必須パーツ:

- `screen-list`: 作る画面の全部を並べ、部品と行き先を決めに行く

## 読む

### `flow.model`

画面、画面の中の部品、遷移をまとめた物。段は `read`。使うパーツ: `screen-list`

今の口: `GET /api/projects/:project/export/model.json`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `screens[].domainName` | 文字 (空あり) | 必ず |
| `screens[].id` | 文字 | 必ず |
| `screens[].name` | 文字 | 必ず |
| `screens[].requirements` | 並び | 必ず |
| `screens[].widgets` | 並び | 必ず |

1 件も無い時: 「画面はまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 行う

### `layouts.create`

シーンを登録する。解析で見つけた候補から登録する時は、その番号も渡す。段は `write`。使うパーツ: `screen-list`

今の口: `POST /api/projects/:project/layouts`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `name` | 文字、200 文字まで | 必須 | 入力欄「名前」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `kind` | `world-3d` `world-2d` `ui-2d` | 任意 | `ui-2d` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `anatomia_scene_already_registered`: このシーンは、もう登録されています。

## 移る先

`#code-domains`、`#exports`、`#flow-screen`、`#map`、`#project`、`#talk`
