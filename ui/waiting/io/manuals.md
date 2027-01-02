# 説明書 (`manuals`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

仕様と実装の資料から作る、使う人のための説明書です。

開く所: `#manuals`

受け取る値 (`#manuals?名前=値`): `project`

必須パーツ:

- `manual-list`: 機能の使い方を、ふつうの言葉の説明書で読む

## 読む

### `manuals.list`

機能の説明書。案だけの物は、編集できる人にだけ出る。段は `read`。使うパーツ: `manual-list`

今の口: `GET /api/projects/:project/manuals`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `limit` | 整数 | 任意 | `200` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].id` | 文字 | 必ず |
| `items[].published` | 真偽 | 必ず |
| `items[].title` | 文字 | 必ず |

1 件も無い時: 「説明書はまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_page`: 続きの場所が正しくありません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

### `manuals.sources`

説明書の元にできる仕様か断片。段は `read`。使うパーツ: `manual-new`

今の口: `GET /api/projects/:project/manuals/sources`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `kind` | `spec` `fragment` | 任意 | `{$state.kind}` |
| `limit` | 整数 | 任意 | `200` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items` | 並び | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].title` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_page`: 続きの場所が正しくありません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

## 行う

### `manuals.make`

資料から、説明書の案を AI に作らせる。出している説明書は変わらない。段は `human`。行う前に確かめる。使うパーツ: `manual-new`

**Praeforma (C++) に、まだ口が無い。** 今の口は、画面が作った番号 (UUID) を必ず要る。入力欄では作れないので、画面の口の requestId から番号を作る操作にする。 想定する口: `POST /api/projects/:project/manuals/generate`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `spec` | 文字 | 必須 | 入力欄「元にする仕様か断片」 |
| `reference` | 文字、300 文字まで | 必須 | 入力欄「実装の資料の出どころ」 |
| `version` | 文字、200 文字まで | 必須 | 入力欄「実装の資料の版」 |
| `content` | 文字、80000 文字まで | 必須 | 入力欄「実装の資料の中身」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `id` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_manual_source`: 資料の出どころ、版、中身を確かめてください。中身は 20 文字以上です。
- `manual_spec_not_found`: 元にする仕様か断片が見つかりません。
- `manual_source_too_large`: 資料が多すぎます。範囲を絞ってください。
- `manual_insufficient_material`: 資料だけでは説明書を書けませんでした。資料を足してください。
- `manual_quality_check_failed`: 言葉と図の確かめを通りませんでした。資料を見直してください。
- `manual_source_changed`: 元の仕様が変わりました。資料から作り直してください。
- `manual_revision_conflict`: ほかの人が先にこの説明書を変えました。新しい中身を確かめてください。

## 移る先

`#manual`、`#project`
