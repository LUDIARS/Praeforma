# 仕様の計測と契約 (`spec-terms`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#spec-terms`

受け取る値 (`#spec-terms?名前=値`): `project`、`id`

必須パーツ:

- `spec-body`: 仕様の本文と条件を読む
- `spec-measures`: 何で測り、何を満たせば報酬になるかを決める

## 読む

### `specs.read`

仕様 1 件の計測、契約と、決まっていない所。段は `read`。使うパーツ: `spec-body`、`spec-measures`

今の口: `GET /api/projects/:project/specs/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `spec.category` | `behavior` `appearance` `data` `interaction` | 必ず |
| `spec.code` | 文字 | 必ず |
| `spec.contracts[].condition` | 文字 | 必ず |
| `spec.contracts[].exceptions` | 文字 | 必ず |
| `spec.contracts[].grantTiming` | 文字 | 必ず |
| `spec.contracts[].id` | 文字 | 必ず |
| `spec.contracts[].judgement` | 文字 | 必ず |
| `spec.contracts[].reward.amount` | 数 (空あり) | 必ず |
| `spec.contracts[].reward.content` | 文字 | 必ず |
| `spec.contracts[].reward.unit` | 文字 (空あり) | 必ず |
| `spec.contracts[].subject` | 文字 | 必ず |
| `spec.description` | 文字 (空あり) | 必ず |
| `spec.id` | 文字 | 必ず |
| `spec.measurements[].id` | 文字 | 必ず |
| `spec.measurements[].method` | 文字 | 必ず |
| `spec.measurements[].metric` | 文字 | 必ず |
| `spec.measurements[].observed` | 組 (空あり) | 必ず |
| `spec.measurements[].observed.ref` | 文字 | 無い時がある |
| `spec.measurements[].observed.unit` | 文字 | 無い時がある |
| `spec.measurements[].observed.value` | 数 | 無い時がある |
| `spec.measurements[].period` | 文字 | 必ず |
| `spec.measurements[].subject` | 文字 | 必ず |
| `spec.measurements[].target` | 文字 | 必ず |
| `spec.measurements[].unit` | 文字 | 必ず |
| `spec.postconditions` | 文字の並び | 必ず |
| `spec.preconditions` | 文字の並び | 必ず |
| `spec.priority` | `must` `should` `could` `wont` | 必ず |
| `spec.status` | `draft` `review` `approved` `obsolete` | 必ず |
| `spec.title` | 文字 | 必ず |
| `spec.version` | 整数 | 必ず |
| `term_issues` | 並び | 必ず |
| `term_issues[].message` | 文字 | 必ず |

1 件も無い時: 「測る物は書いていません。」、「契約は書いていません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。

## 行う

### `specs.untie`

仕様から、計測か契約を 1 つ外す。段は `write`。行う前に確かめる。使うパーツ: `spec-measures`

**Praeforma (C++) に、まだ口が無い。** 今は、外した後の並びを画面が作って送っている。 想定する口: `PATCH /api/projects/:project/specs/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$reads.one.spec.id}` |
| `prev_version` | 整数 | 必須 | `{$reads.one.spec.version}` |
| `kind` | `measurement` `contract` | 必須 | `measurement`、`contract` |
| `term` | 文字、64 文字まで | 必須 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。
- `version_conflict`: ほかの人が先にこの仕様を変えました。新しい中身を確かめてください。

### `specs.measure`

仕様に、数で測る物を足す。段は `write`。使うパーツ: `spec-measures`

**Praeforma (C++) に、まだ口が無い。** 今の口は、計測の並びを丸ごと入れ替える。画面が前の並びに足して送っている。1 件ずつ足す操作にする。 想定する口: `PATCH /api/projects/:project/specs/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `metric` | 文字、200 文字まで | 必須 | 入力欄「何を測るか」 |
| `unit` | 文字、50 文字まで | 必須 | 入力欄「単位」 |
| `subject` | 文字、200 文字まで | 任意 | 入力欄「対象」 |
| `method` | 文字、2000 文字まで | 任意 | 入力欄「測り方」 |
| `period` | 文字、200 文字まで | 任意 | 入力欄「期間とまとめ方」 |
| `target` | 文字、2000 文字まで | 任意 | 入力欄「目標や判定」 |
| `observedValue` | 数 | 任意 | 入力欄「実測の値」 |
| `observedUnit` | 文字、50 文字まで | 任意 | 入力欄「実測の単位」 |
| `observedAt` | 文字、40 文字まで | 任意 | 入力欄「測った時」 |
| `observedRef` | 文字、500 文字まで | 任意 | 入力欄「実測の根拠」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$reads.one.spec.id}` |
| `prev_version` | 整数 | 必須 | `{$reads.one.spec.version}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。
- `version_conflict`: ほかの人が先にこの仕様を変えました。新しい中身を確かめてください。

実測は、値と根拠がそろった時だけ残す。

### `specs.contract`

仕様に、条件と報酬を足す。段は `write`。使うパーツ: `spec-measures`

**Praeforma (C++) に、まだ口が無い。** 計測と同じ。契約の並びを、画面が組み立て直している。 想定する口: `PATCH /api/projects/:project/specs/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `condition` | 文字、2000 文字まで | 任意 | 入力欄「成り立つ条件」 |
| `subject` | 文字、200 文字まで | 任意 | 入力欄「対象」 |
| `judgement` | 文字、2000 文字まで | 任意 | 入力欄「判定の仕方と根拠」 |
| `rewardContent` | 文字、500 文字まで | 任意 | 入力欄「報酬の中身」 |
| `amount` | 数 | 任意 | 入力欄「報酬の量」 |
| `rewardUnit` | 文字、50 文字まで | 任意 | 入力欄「報酬の単位」 |
| `grantTiming` | 文字、500 文字まで | 任意 | 入力欄「渡す時」 |
| `exceptions` | 文字、2000 文字まで | 任意 | 入力欄「例外と取り消し」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$reads.one.spec.id}` |
| `prev_version` | 整数 | 必須 | `{$reads.one.spec.version}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。
- `version_conflict`: ほかの人が先にこの仕様を変えました。新しい中身を確かめてください。

## 移る先

`#spec-book`、`/ui/#spec?project={$state.project}&id={$state.id}`
