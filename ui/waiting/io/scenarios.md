# シナリオ (`scenarios`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

操作する事も、見て感じる事も、届けたい体験として書きます。

開く所: `#scenarios`

受け取る値 (`#scenarios?名前=値`): `project`

必須パーツ:

- `scenario-list`: やりたい体験を、流れに沿って書いた物から選ぶ、足す

## 読む

### `scenarios.list`

シナリオの一覧。段は `read`。使うパーツ: `scenario-list`

今の口: `GET /api/projects/:project/ux-design/scenarios`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].actor` | 文字 | 必ず |
| `items[].category` | `gameplay` `expression` | 必ず |
| `items[].goal` | 文字 | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].name` | 文字 | 必ず |
| `items[].status` | `draft` `reviewed` | 必ず |

1 件も無い時: 「シナリオはまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。

## 行う

### `scenarios.create`

シナリオを作る。段は `write`。使うパーツ: `scenario-list`

今の口: `POST /api/projects/:project/ux-design/scenarios`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `category` | `gameplay` `expression` | 任意 | 入力欄「分け方」 |
| `name` | 文字、200 文字まで | 必須 | 入力欄「名前」 |
| `actor` | 文字、500 文字まで | 必須 | 入力欄「体験する人」 |
| `context` | 文字、4000 文字まで | 任意 | 入力欄「どんな時に」 |
| `goal` | 文字、4000 文字まで | 必須 | 入力欄「やりたい事 (流れに沿って)」 |
| `experience` | 文字、4000 文字まで | 必須 | 入力欄「つながる体験」 |
| `successOutcome` | 文字、4000 文字まで | 必須 | 入力欄「どうなれば成功か」 |
| `visualDirection` | 文字、16000 文字まで | 任意 | 入力欄「シーン全体の表現の指示」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `scenario.id` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `scenario_experience_required`: つながる体験を書いてください。
- `scenario_visual_direction_required`: 表現のシナリオには、表現の指示が要ります。

## 移る先

`#project`、`#scenario`
