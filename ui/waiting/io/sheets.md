# 企画概要書 (`sheets`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

企画を 1 枚で伝える紙です。

開く所: `#sheets`

受け取る値 (`#sheets?名前=値`): `project`

必須パーツ:

- `sheet-progress`: 頼んだ作成が進んでいるか、止まっていないかを知る
- `sheet-list`: 企画を 1 枚で伝える紙を選ぶ、作る

## 読む

### `sheets.progress`

企画概要書を作っている途中か、前の失敗と、自動で作り直す予定。段は `read`。使うパーツ: `sheet-progress`

今の口: `GET /api/projects/:project/concept-sheets/generation`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `autoUpdate.scheduledAt` | ISO 8601 の時刻 (空あり) | 必ず |
| `job.error` | 文字 | 無い時がある |
| `job.startedAt` | ISO 8601 の時刻 | 無い時がある |
| `job.state` | `running` `failed` | 無い時がある |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

### `sheets.list`

プロジェクトの企画概要書。どれも一番新しい版。段は `read`。使うパーツ: `sheet-list`

今の口: `GET /api/projects/:project/concept-sheets`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `limit` | 整数 | 任意 | `100` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `items[].autoUpdate` | 真偽 | 必ず |
| `items[].catchcopy` | 文字 | 必ず |
| `items[].freshness` | `current` `outdated` | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].rv` | 整数 | 必ず |
| `items[].title` | 文字 | 必ず |
| `items[].updatedAt` | ISO 8601 の時刻 | 必ず |

1 件も無い時: 「企画概要書はまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_page`: 続きの場所が正しくありません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

### `visuals.list`

登録した画像の名前と種類。画像そのものは入らない。段は `read`。使うパーツ: `sheet-list`

今の口: `GET /api/projects/:project/visuals`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items` | 並び | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].kind` | `key_visual` `concept_art` `screenshot` | 必ず |
| `items[].label` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 行う

### `sheets.make`

企画概要書を AI に作らせるか、作り直させる。数分から十数分かかる。段は `human`。行う前に確かめる。使うパーツ: `sheet-list`

**Praeforma (C++) に、まだ口が無い。** 今の口は、画面が作った番号 (UUID) を必ず要る。入力欄では作れないので、画面の口の requestId から番号を作る操作にする。 候補の画像も、前と同じという語か番号の並びのどちらかで、形が 2 つある。 想定する口: `POST /api/projects/:project/concept-sheets/generate`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `visuals` | 文字の並び | 任意 | 入力欄「候補の画像 (6 枚まで)」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_concept_sheet_request`: 作り方の指定が正しくありません。
- `concept_sheet_generation_busy`: 別の企画概要書を作っている途中です。終わってから行ってください。
- `concept_sheet_revision_conflict`: 別の変更が先に保存されました。開き直してください。
- `concept_sheet_ux_empty`: UX の狙いがまだ空です。先に書いてください。
- `concept_sheet_visuals_required`: 候補にできる画像がありません。ビジュアルに登録してください。
- `invalid_visual_selection`: 選んだ画像が見つかりません。選び直してください。
- `scene_images_required`: 候補の画像を 1 枚以上選んでください。
- `scene_images_too_large`: 候補の画像が大きすぎます。合わせて 16MB までです。

候補を 1 枚も選ばない時、作り直しなら前の候補、初めてなら既定の候補を使う。id が無ければ新しく作る。

## 移る先

`#project`、`#sheet`
