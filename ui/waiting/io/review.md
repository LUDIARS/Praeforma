# 仕様確認 (`review`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

仕様を読んで確かめる画面です。登録と整理は、ほかの画面で行います。

開く所: `#review`

受け取る値 (`#review?名前=値`): `project`、`kind` (初めは structured)

必須パーツ:

- `review-counts`: 断片が体系へどれだけ整理されたかを知る
- `spec-book-list`: 今の版の仕様を、分類ごとに読む
- `fragment-pile`: 整理していない断片と、却下した訳を確かめる

## 読む

### `fragments.counts`

断片の数。未整理、採用、却下。段は `read`。使うパーツ: `review-counts`

今の口: `GET /api/projects/:project/spec-fragments/counts`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `integrated` | 整数 | 必ず |
| `pending` | 整数 | 必ず |
| `rejected` | 整数 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

### `specs.find`

体系の仕様を、計測と契約まで含めて読む。段は `read`。使うパーツ: `spec-book-list`

今の口: `GET /api/projects/:project/specs`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `limit` | 整数 | 任意 | `200` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].category` | `behavior` `appearance` `data` `interaction` | 必ず |
| `items[].code` | 文字 | 必ず |
| `items[].description` | 文字 (空あり) | 必ず |
| `items[].group` | 形の決まらない値 | 無い時がある |
| `items[].id` | 文字 | 必ず |
| `items[].priority` | `must` `should` `could` `wont` | 必ず |
| `items[].size` | 形の決まらない値 | 無い時がある |
| `items[].status` | `draft` `review` `approved` `obsolete` | 必ず |
| `items[].title` | 文字 | 必ず |
| `items[].updatedAt` | ISO 8601 の時刻 | 必ず |
| `items[].version` | 整数 | 必ず |
| `total` | 整数 | 必ず |

1 件も無い時: 「体系の仕様はまだありません。断片がまとまったら、体系へ整理します。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

### `fragments.find`

仕様の断片を、整理の結果で絞って読む。新しい順。段は `read`。使うパーツ: `fragment-pile`

今の口: `GET /api/projects/:project/spec-fragments`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `disposition` | `pending` `integrated` `rejected` | 任意 | `{$props.only}` |
| `limit` | 整数 | 任意 | `{$state.limit\|num}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `hasMore` | 真偽 | 必ず |
| `items[].content` | 文字 | 必ず |
| `items[].createdAt` | ISO 8601 の時刻 | 必ず |
| `items[].disposition.reason` | 文字 (空あり) | 必ず |
| `items[].disposition.state` | `pending` `integrated` `rejected` | 必ず |
| `items[].disposition.version` | 文字 (空あり) | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].implementationEvidence` | 文字 | 必ず |
| `items[].implementationState` | `unverified` `unimplemented` `implemented` | 必ず |
| `items[].revision` | 整数 | 必ず |
| `items[].source` | 文字 | 必ず |

1 件も無い時: 「ここに当たる断片はありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_page`: 続きの場所が正しくありません。
- `invalid_disposition`: 絞り込みの値が正しくありません。
- `invalid_limit`: 件数の決め方が正しくありません。
- `invalid_offset`: 続きの場所が正しくありません。

## 行う

### `fragments.mark`

断片が実装されているかを、根拠と一緒に決める。段は `write`。使うパーツ: `fragment-mark`

今の口: `PATCH /api/projects/:project/spec-fragments/:id/implementation`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `implementationState` | `unverified` `unimplemented` `implemented` | 必須 | 入力欄「実装の状態」 |
| `implementationEvidence` | 文字、4000 文字まで | 必須 | 入力欄「確かめた根拠」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.fragment.id}` |
| `expectedRevision` | 整数 | 必須 | `{$props.fragment.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_implementation_state`: 実装済みにする時は、確かめた根拠を書いてください。
- `fragment_not_found`: この断片は見つかりません。
- `fragment_revision_conflict`: ほかの人が先にこの断片を変えました。新しい中身を確かめてください。

## 移る先

`#fragments`、`#project`、`#review`、`#spec-book`、`#spec-terms`
