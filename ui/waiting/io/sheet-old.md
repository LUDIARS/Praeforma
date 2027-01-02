# 企画概要書の前の版 (`sheet-old`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#sheet-old`

受け取る値 (`#sheet-old?名前=値`): `project`、`id`、`rv`

必須パーツ:

- `sheet-past`: 前の版で、何をどう伝えていたかを見返す

## 読む

### `sheets.version`

企画概要書の、前の版。段は `read`。使うパーツ: `sheet-past`

今の口: `GET /api/projects/:project/concept-sheets/:id/versions/:rv`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `rv` | 整数 | 必須 | `{$props.rv\|num}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `sheet.createdAt` | ISO 8601 の時刻 | 必ず |
| `sheet.design.concept` | 文字 | 必ず |
| `sheet.design.html` | 文字 | 必ず |
| `sheet.design.scene.label` | 文字 | 必ず |
| `sheet.design.scene.reason` | 文字 | 必ず |
| `sheet.design.sections` | 文字の並び | 必ず |
| `sheet.design.title` | 文字 | 必ず |
| `sheet.images` | 並び | 必ず |
| `sheet.kind` | `create` `regenerate` `auto` `migrated` | 必ず |
| `sheet.latestRv` | 整数 | 必ず |
| `sheet.rv` | 整数 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `concept_sheet_not_found`: この企画概要書は見つかりません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_rv`: その版はありません。

## 移る先

`#sheet`
