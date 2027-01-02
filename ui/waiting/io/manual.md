# 説明書の中身 (`manual`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#manual`

受け取る値 (`#manual?名前=値`): `project`、`id`

必須パーツ:

- `manual-read`: 機能で何ができるかと、手順と条件を読む

## 読む

### `manuals.show`

説明書 1 つ。案と元の資料は、編集できる人にだけ入る。段は `read`。使うパーツ: `manual-desk`、`manual-read`

今の口: `GET /api/projects/:project/manuals/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `manual.document` | 組 (空あり) | 必ず |
| `manual.document.diagram.caption` | 文字 | 無い時がある |
| `manual.document.diagram.steps[].branches` | 並び | 無い時がある |
| `manual.document.diagram.steps[].branches[].condition` | 文字 | 無い時がある |
| `manual.document.diagram.steps[].branches[].result` | 文字 | 無い時がある |
| `manual.document.diagram.steps[].label` | 文字 | 無い時がある |
| `manual.document.purpose` | 文字 | 無い時がある |
| `manual.document.sections[].heading` | 文字 | 無い時がある |
| `manual.document.sections[].text` | 文字 | 無い時がある |
| `manual.document.title` | 文字 | 無い時がある |
| `manual.freshness` | `current` `outdated` `unavailable` | 必ず |
| `manual.proposal` | 組 (空あり) | 無い時がある |
| `manual.proposal.diagram.caption` | 文字 | 無い時がある |
| `manual.proposal.diagram.steps[].branches` | 並び | 無い時がある |
| `manual.proposal.diagram.steps[].branches[].condition` | 文字 | 無い時がある |
| `manual.proposal.diagram.steps[].branches[].result` | 文字 | 無い時がある |
| `manual.proposal.diagram.steps[].label` | 文字 | 無い時がある |
| `manual.proposal.purpose` | 文字 | 無い時がある |
| `manual.proposal.sections[].heading` | 文字 | 無い時がある |
| `manual.proposal.sections[].text` | 文字 | 無い時がある |
| `manual.proposal.title` | 文字 | 無い時がある |
| `manual.revision` | 整数 | 必ず |
| `manual.source` | 組 (空あり) | 無い時がある |
| `manual.source.implementation.content` | 文字 | 無い時がある |
| `manual.source.implementation.reference` | 文字 | 無い時がある |
| `manual.source.implementation.version` | 文字 | 無い時がある |
| `manual.source.specId` | 文字 | 無い時がある |
| `manual.updatedAt` | ISO 8601 の時刻 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `manual_not_found`: この説明書は見つかりません。

### `manuals.sources`

説明書の元にできる仕様か断片。段は `read`。使うパーツ: `manual-desk`

今の口: `GET /api/projects/:project/manuals/sources`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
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

### `manuals.publish`

説明書の案を、そのまま読む人へ出す版にする。段は `human`。行う前に確かめる。使うパーツ: `manual-desk`

今の口: `PUT /api/projects/:project/manuals/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.one.manual.revision}` |
| `basis` | `saved` `proposal` | 必須 | `proposal` |
| `document` | 組 | 必須 | `{$reads.one.manual.proposal}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_manual_document`: 説明の空いた所、長さ、言葉を確かめてください。
- `manual_not_found`: この説明書は見つかりません。
- `manual_basis_missing`: 元の資料が残っていません。資料から作り直してください。
- `manual_source_changed`: 元の仕様が変わりました。資料から作り直してください。
- `manual_revision_conflict`: ほかの人が先にこの説明書を変えました。新しい中身を確かめてください。

### `manuals.revise`

説明書の文を 1 か所だけ直す。直した物は案になる。段は `write`。使うパーツ: `manual-desk`

**Praeforma (C++) に、まだ口が無い。** 今の口は、説明書の全体を 1 度に受ける。画面が組み立てている。 想定する口: `PUT /api/projects/:project/manuals/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `place` | `title` `purpose` `section` `caption` `step` | 必須 | 入力欄「直す所」 |
| `index` | 整数 | 任意 | 入力欄「何番目か」 |
| `heading` | 文字、100 文字まで | 任意 | 入力欄「見出し」 |
| `text` | 文字、1200 文字まで | 必須 | 入力欄「新しい文」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.one.manual.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_manual_document`: 説明の空いた所、長さ、言葉を確かめてください。
- `manual_not_found`: この説明書は見つかりません。
- `manual_revision_conflict`: ほかの人が先にこの説明書を変えました。新しい中身を確かめてください。

説明と図の段を足す、消す、条件を足す事は、今までの画面で行う。

### `manuals.make`

資料から、説明書の案を AI に作らせる。出している説明書は変わらない。段は `human`。行う前に確かめる。使うパーツ: `manual-desk`

**Praeforma (C++) に、まだ口が無い。** 今の口は、画面が作った番号 (UUID) を必ず要る。入力欄では作れないので、画面の口の requestId から番号を作る操作にする。 想定する口: `POST /api/projects/:project/manuals/generate`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `spec` | 文字 | 必須 | 入力欄「元にする仕様か断片」 |
| `reference` | 文字、300 文字まで | 必須 | 入力欄「実装の資料の出どころ」 |
| `version` | 文字、200 文字まで | 必須 | 入力欄「実装の資料の版」 |
| `content` | 文字、80000 文字まで | 必須 | 入力欄「実装の資料の中身」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 任意 | `{$props.id}` |
| `expectedRevision` | 整数 | 任意 | `{$reads.one.manual.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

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

`#manuals`、`/projects/{$state.project}?tab=specs&spec_kind=manual`
