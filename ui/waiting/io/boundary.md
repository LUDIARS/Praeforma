# 境界を直す (`boundary`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#boundary`

受け取る値 (`#boundary?名前=値`): `project`、`scenario`、`id`

必須パーツ:

- `boundary-desk`: AI の案のままでは合わない区切りを、人の言葉で直す

## 読む

### `boundaries.drafts`

境界の案を直している途中の物。段は `read`。使うパーツ: `boundary-desk`

**Praeforma (C++) に、まだ口が無い。** 直している途中の境界は、今は画面のメモリにだけある。 想定する口: `GET /api/projects/:project/ux-design/scenarios/:scenario/proposals/:id/draft`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `scenario` | 文字、40 文字まで | 必須 | `{$props.scenario}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items` | 並び | 必ず |
| `items[].classification` | `core` `supporting` `generic` | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].in_scope` | 文字 | 必ず |
| `items[].interactions` | 文字 | 必ず |
| `items[].name` | 文字 | 必ず |
| `items[].out_of_scope` | 文字 | 必ず |
| `items[].responsibility` | 文字 | 必ず |
| `items[].rules` | 文字 | 必ず |
| `items[].ubiquitous_language` | 文字 | 必ず |
| `items[].useCases` | 文字の並び | 必ず |
| `proposal.name` | 文字 | 必ず |
| `proposal.purpose` | 文字 | 必ず |
| `proposal.revision` | 整数 | 必ず |

1 件も無い時: 「境界がありません。1 つ以上足してください。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_boundary_proposal_not_found`: この境界の案は見つかりません。

## 行う

### `boundaries.draft`

直している途中の境界を、足すか直す。並びは 1 行に 1 つ書く。段は `write`。使うパーツ: `boundary-desk`

**Praeforma (C++) に、まだ口が無い。** 上と同じ。 想定する口: `PUT /api/projects/:project/ux-design/scenarios/:scenario/proposals/:id/draft`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `name` | 文字、200 文字まで | 必須 | 入力欄「名前」 |
| `classification` | `core` `supporting` `generic` | 必須 | 入力欄「分類」 |
| `responsibility` | 文字、4000 文字まで | 必須 | 入力欄「する事」 |
| `in_scope` | 文字、8000 文字まで | 任意 | 入力欄「中に入る物」 |
| `out_of_scope` | 文字、8000 文字まで | 任意 | 入力欄「外に置く物」 |
| `rules` | 文字、8000 文字まで | 任意 | 入力欄「決まり」 |
| `ubiquitous_language` | 文字、8000 文字まで | 任意 | 入力欄「共通の言葉」 |
| `interactions` | 文字、8000 文字まで | 任意 | 入力欄「ほかとのやり取り」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `scenario` | 文字、40 文字まで | 必須 | `{$props.scenario}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `boundary` | 文字 | 任意 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_boundary_proposal_not_found`: この境界の案は見つかりません。

### `boundaries.drop`

直している途中の境界を 1 つ外す。段は `write`。使うパーツ: `boundary-desk`

**Praeforma (C++) に、まだ口が無い。** 上と同じ。 想定する口: `DELETE /api/projects/:project/ux-design/scenarios/:scenario/proposals/:id/draft/:boundary`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `scenario` | 文字、40 文字まで | 必須 | `{$props.scenario}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `boundary` | 文字 | 必須 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_boundary_proposal_not_found`: この境界の案は見つかりません。

### `boundaries.settle`

直した境界で決める。決め直せない。段は `human`。行う前に確かめる。使うパーツ: `boundary-desk`

**Praeforma (C++) に、まだ口が無い。** 今の口は、境界の並びを画面から受ける。途中の物をサービスが持てば、番号だけで決められる。 想定する口: `POST /api/projects/:project/ux-design/scenarios/:scenario/proposals/:id/decisions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `action` | `revise` `split` `merge` | 必須 | 入力欄「決め方」 |
| `rationale` | 文字、8000 文字まで | 必須 | 入力欄「そう決めた訳」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `scenario` | 文字、40 文字まで | 必須 | `{$props.scenario}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `expected_proposal_revision` | 整数 | 必須 | `{$reads.draft.proposal.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_boundary_proposal_not_found`: この境界の案は見つかりません。
- `ux_boundary_proposal_revision_conflict`: この案は、もう変わっています。読み直してください。
- `ux_analysis_stale`: 案を作った後に、シナリオが変わりました。案を作り直してください。
- `decision_boundary_reference_mismatch`: 境界の名前が重なっているか、使う場面が合いません。
- `ux_boundary_already_decided`: この案は、もう決まっています。

## 移る先

`#boundaries`
