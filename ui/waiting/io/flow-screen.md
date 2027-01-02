# 画面の部品と遷移 (`flow-screen`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#flow-screen`

受け取る値 (`#flow-screen?名前=値`): `project`、`id`

必須パーツ:

- `screen-parts`: 画面に置く物と、押した時にどこへ行くかを決める

## 読む

### `flow.model`

画面、画面の中の部品、遷移をまとめた物。段は `read`。使うパーツ: `screen-parts`

今の口: `GET /api/projects/:project/export/model.json`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `screens` | 並び | 必ず |
| `screens[].description` | 文字 (空あり) | 必ず |
| `screens[].id` | 文字 | 必ず |
| `screens[].name` | 文字 | 必ず |
| `screens[].widgets` | 並び | 必ず |
| `screens[].widgets[].action` | 文字 (空あり) | 必ず |
| `screens[].widgets[].label` | 文字 (空あり) | 必ず |
| `screens[].widgets[].name` | 文字 | 必ず |
| `screens[].widgets[].placementId` | 文字 | 必ず |
| `screens[].widgets[].widget` | 文字 (空あり) | 必ず |
| `transitions[].condition` | 文字 | 必ず |
| `transitions[].fromLayoutId` | 文字 | 必ず |
| `transitions[].id` | 文字 | 必ず |
| `transitions[].label` | 文字 (空あり) | 必ず |
| `transitions[].toLayoutId` | 文字 | 必ず |
| `transitions[].trigger` | 文字 | 必ず |

1 件も無い時: 「この画面は見つかりません。」、「部品はまだありません。」、「遷移はまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 行う

### `widgets.create`

画面に部品を仮に置く。段は `write`。使うパーツ: `screen-parts`

今の口: `POST /api/projects/:project/layouts/:layout/widgets`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `widget` | `button` `label` `list` `input` `image` `tab` `modal` `custom` | 必須 | 入力欄「種類」 |
| `label` | 文字、200 文字まで | 必須 | 入力欄「見せる文字」 |
| `action` | `navigate` `submit` `toggle` `none` | 任意 | 入力欄「押した時」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `layout` | 文字、40 文字まで | 必須 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。

### `transitions.remove`

遷移を消す。戻せない。段は `human`。行う前に確かめる。使うパーツ: `screen-parts`

今の口: `DELETE /api/projects/:project/transitions/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。

### `transitions.create`

画面から画面への遷移を足す。段は `write`。使うパーツ: `screen-parts`

今の口: `POST /api/projects/:project/transitions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `to_layout_id` | 文字 | 必須 | 入力欄「行き先」 |
| `source_object_id` | 文字 (空あり) | 任意 | 入力欄「元の部品」 |
| `trigger` | 文字、86 文字まで | 任意 | 入力欄「操作」、入力欄「出来事の名前」、`event:{$input.trigger}` |
| `condition` | 文字、500 文字まで | 任意 | 入力欄「条件」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `from_layout_id` | 文字 | 必須 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `from_layout_not_in_project`: 元の画面が見つかりません。
- `to_layout_not_in_project`: 行き先の画面が見つかりません。
- `source_object_not_found`: 元の部品が見つかりません。
- `source_object_not_on_from_layout`: 元の部品は、この画面にありません。
- `transition_exists`: 同じ遷移が、もうあります。

きっかけは tap、submit、timeout か、event: で始まる名前。

## 移る先

`#flow`、`#handoff`、`#talk`、`/projects/{$props.project}/layouts/{id}`
