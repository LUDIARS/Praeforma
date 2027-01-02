# 遷移図 (`map`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#map`

受け取る値 (`#map?名前=値`): `project`、`id`

必須パーツ:

- `map-view`: 画面どうしのつながりを、図で見渡す
- `map-scene`: 1 つの画面に、どの仕様と行き先があるかを読む

## 読む

### `map.show`

シーンと、そこに置いた仕様、行き先。どのシーンにも置いていない仕様も出す。段は `read`。使うパーツ: `map-scene`、`map-view`

今の口: `GET /api/projects/:project/scene-map`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `scenes` | 並び | 必ず |
| `scenes[].description` | 文字 (空あり) | 必ず |
| `scenes[].id` | 文字 | 必ず |
| `scenes[].imported` | 真偽 | 必ず |
| `scenes[].incomingCount` | 整数 | 必ず |
| `scenes[].isDefault` | 真偽 | 必ず |
| `scenes[].kind` | 文字 | 必ず |
| `scenes[].name` | 文字 | 必ず |
| `scenes[].outgoing[].condition` | 文字 | 必ず |
| `scenes[].outgoing[].id` | 文字 | 必ず |
| `scenes[].outgoing[].label` | 文字 (空あり) | 必ず |
| `scenes[].outgoing[].toLayoutId` | 文字 | 必ず |
| `scenes[].outgoing[].toName` | 文字 | 必ず |
| `scenes[].outgoing[].trigger` | 文字 | 必ず |
| `scenes[].specs[].code` | 文字 | 必ず |
| `scenes[].specs[].id` | 文字 | 必ず |
| `scenes[].specs[].priority` | `must` `should` `could` `wont` | 必ず |
| `scenes[].specs[].status` | `draft` `review` `approved` `obsolete` | 必ず |
| `scenes[].specs[].title` | 文字 | 必ず |
| `scenes[].specs[].via` | `scene` `actor` | 必ず |
| `unplacedSpecs` | 並び | 必ず |
| `unplacedSpecs[].code` | 文字 | 必ず |
| `unplacedSpecs[].id` | 文字 | 必ず |
| `unplacedSpecs[].priority` | `must` `should` `could` `wont` | 必ず |
| `unplacedSpecs[].status` | `draft` `review` `approved` `obsolete` | 必ず |
| `unplacedSpecs[].title` | 文字 | 必ず |

1 件も無い時: 「行き先はまだありません。」、「仕様はまだ置いていません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 移る先

`#exports`、`#flow`、`#layouts`、`#map`、`#project`、`#spec-terms`、`/projects/{$props.project}/layouts/{id}`、`/projects/{$props.project}?tab=flow-diagram`
