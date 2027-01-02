# UX の狙い (`aim`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#aim`

受け取る値 (`#aim?名前=値`): `project`

必須パーツ:

- `aim-words`: だれに何を届ける企画かを、1 か所で読んで決める
- `constraint-list`: UX を考える時に守る条件を、並べて見る

## 読む

### `aim.show`

UX の狙い。価値の一文、ターゲット、遊ばれ方、感情、ゴール。段は `read`。使うパーツ: `aim-words`

今の口: `GET /api/projects/:project/ux-goal`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `definition.catchcopy` | 文字 | 必ず |
| `definition.catchcopyOrigin` | 文字 | 必ず |
| `definition.design` | 文字 | 必ず |
| `definition.emotions` | 文字 | 必ず |
| `definition.experience` | 文字 | 必ず |
| `definition.goal` | 文字 | 必ず |
| `definition.revision` | 整数 | 必ず |
| `definition.story` | 文字 | 必ず |
| `definition.target` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

### `constraints.list`

企画、技術、運用などの制約。段は `read`。使うパーツ: `constraint-list`

今の口: `GET /api/projects/:project/constraints`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `items[].detail` | 文字 | 必ず |
| `items[].group` | 形の決まらない値 | 無い時がある |
| `items[].id` | 文字 | 必ず |
| `items[].kind` | `planning` `technical` `other` | 必ず |
| `items[].revision` | 整数 | 必ず |
| `items[].size` | 形の決まらない値 | 無い時がある |
| `items[].title` | 文字 | 必ず |

1 件も無い時: 「制約はまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 行う

### `aim.save`

UX の狙いを書き直す。ほかの人が先に直していたら断る。段は `write`。使うパーツ: `aim-words`

今の口: `PUT /api/projects/:project/ux-goal`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `catchcopy` | 文字、80 文字まで | 任意 | 入力欄「目指す価値 (改行しない 1 文)」 |
| `target` | 文字、20000 文字まで | 任意 | 入力欄「ターゲットユーザー」 |
| `story` | 文字、20000 文字まで | 任意 | 入力欄「遊ばれ方、使われ方」 |
| `experience` | 文字、20000 文字まで | 必須 | 入力欄「目指す体験」 |
| `emotions` | 文字、20000 文字まで | 任意 | 入力欄「かかわる感情」 |
| `design` | 文字、20000 文字まで | 必須 | 入力欄「体験の設計」 |
| `goal` | 文字、20000 文字まで | 必須 | 入力欄「ゴール」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.aim.definition.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `project_not_found`: このプロジェクトは見つかりません。
- `ux_goal_revision_conflict`: ほかの人が先に UX の狙いを変えました。新しい中身を確かめてください。

価値の一文は改行を受けない。だれが考えた文か (catchcopyOrigin は空、human、ai) は、サービスが決める。

### `constraints.update`

制約を直す。段は `write`。使うパーツ: `constraint-list`

今の口: `PUT /api/projects/:project/constraints/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `kind` | `planning` `technical` `other` | 必須 | 入力欄「種類」 |
| `title` | 文字、80 文字まで | 必須 | 入力欄「見出し」 |
| `detail` | 文字、4000 文字まで | 任意 | 入力欄「説明」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{id}` |
| `expectedRevision` | 整数 | 必須 | `{revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_constraint`: 見出しは 1 行で 80 文字まで、説明は 4000 文字までです。
- `constraint_not_found`: この制約は見つかりません。
- `constraint_revision_conflict`: ほかの人が先にこの制約を変えました。新しい中身を確かめてください。

### `constraints.remove`

制約を消す。戻せない。段は `human`。行う前に確かめる。使うパーツ: `constraint-list`

今の口: `DELETE /api/projects/:project/constraints/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{id}` |
| `expectedRevision` | 整数 | 必須 | `{revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `constraint_not_found`: この制約は見つかりません。
- `constraint_revision_conflict`: ほかの人が先にこの制約を変えました。新しい中身を確かめてください。
- `expected_revision_required`: どの版を変えるのかが分かりません。読み直してください。

## 移る先

`#branches`、`#constraints`、`#domains`、`#project`、`#scenarios`、`#visuals`、`/ui/#ux?project={$state.project}`
