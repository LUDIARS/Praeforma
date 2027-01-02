# 企画概要書の一覧 (`all-sheets`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

全部のプロジェクトの、一番新しい版です。

開く所: `#all-sheets`、メニューにある

必須パーツ:

- `all-sheets-list`: どのプロジェクトがどんな企画かを、1 枚ずつ見比べる

## 読む

### `sheets.all`

全部のプロジェクトの企画概要書。更新が新しい順。段は `read`。使うパーツ: `all-sheets-list`

**Praeforma (C++) に、まだ口が無い。** 今は、画面がプロジェクトの数だけ読みに行き、自分で並べている。 想定する口: `GET /api/concept-sheets`

渡す物は無い。

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `failures` | 並び | 必ず |
| `failures[].error` | 文字 | 必ず |
| `failures[].project` | 文字 | 必ず |
| `failures[].projectName` | 文字 | 必ず |
| `items[].autoUpdate` | 真偽 | 必ず |
| `items[].catchcopy` | 文字 | 必ず |
| `items[].freshness` | `current` `outdated` | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].project` | 文字 | 必ず |
| `items[].projectName` | 文字 | 必ず |
| `items[].rv` | 整数 | 必ず |
| `items[].title` | 文字 | 必ず |
| `items[].updatedAt` | ISO 8601 の時刻 | 必ず |

1 件も無い時: 「企画概要書はまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。

## 移る先

`#sheet`
