# ビジュアル (`visuals`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

企画概要書は、ここの画像から候補を選んで作ります。

開く所: `#visuals`

受け取る値 (`#visuals?名前=値`): `project`

必須パーツ:

- `visual-list`: 企画の絵と今の画面をそろえ、企画概要書に使える物を見分ける

## 読む

### `visuals.list`

登録した画像の名前と種類。画像そのものは入らない。段は `read`。使うパーツ: `visual-list`

今の口: `GET /api/projects/:project/visuals`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `items` | 並び | 必ず |
| `items[].featured` | 真偽 | 必ず |
| `items[].group` | 形の決まらない値 | 無い時がある |
| `items[].id` | 文字 | 必ず |
| `items[].kind` | `key_visual` `concept_art` `screenshot` | 必ず |
| `items[].label` | 文字 | 必ず |
| `items[].note` | 文字 | 必ず |
| `items[].size` | 形の決まらない値 | 無い時がある |
| `items[].updatedAt` | ISO 8601 の時刻 | 必ず |
| `max` | 整数 | 必ず |

1 件も無い時: 「画像はまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 移る先

`#project`、`#visual`、`/projects/{$props.project}?tab=visuals`
