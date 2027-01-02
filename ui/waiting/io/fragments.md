# 断片 (`fragments`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#fragments`

受け取る値 (`#fragments?名前=値`): `project`

必須パーツ:

- `fragment-new`: 決めた事や思いつきを、形を整えずにすぐ残す
- `fragment-pile`: 残した断片と、実装されたかを見て直す

## 読む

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

### `fragments.add`

断片を 1 つ残す。段は `write`。使うパーツ: `fragment-new`

**Praeforma (C++) に、まだ口が無い。** 今の口は、画面が作った番号 (UUID) を必ず要る。入力欄では作れないので、画面の口の requestId から番号を作る操作にする。 想定する口: `POST /api/projects/:project/spec-fragments`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `content` | 文字、20000 文字まで | 必須 | 入力欄「断片」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_fragment`: 断片の中身を書いてください。2 万文字までです。
- `fragment_event_conflict`: 同じ番号の断片が、もうあります。もう一度送ってください。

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

`#project`、`#sprints`、`#versions`
