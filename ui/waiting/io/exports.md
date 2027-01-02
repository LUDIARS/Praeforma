# 書き出し (`exports`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#exports`

受け取る値 (`#exports?名前=値`): `project`、`kind` (初めは spec)

必須パーツ:

- `export-view`: 設計を、ほかの道具や人へ渡せる文にする

## 読む

### `exports.text`

書き出した文。流れ図、仕様書、仕様のまとまり、データの設計。段は `read`。使うパーツ: `export-view`

**Praeforma (C++) に、まだ口が無い。** 流れ図と仕様書の口は、JSON ではなく文字をそのまま返す。ほかの 3 つは、今は画面が作っている。 想定する口: `GET /api/projects/:project/export/:kind`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `kind` | `flow` `spec` `spec-view` `data-json` `data-list` | 必須 | `{$props.now}` |
| `group` | `none` `domain` | 任意 | `{$state.group}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `name` | 文字 | 必ず |
| `text` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

## 移る先

`#exports`、`#project`
