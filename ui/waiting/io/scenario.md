# シナリオの中身 (`scenario`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#scenario`

受け取る値 (`#scenario?名前=値`): `project`、`id`

必須パーツ:

- `scenario-body`: だれのどんな体験を作るのかを、言葉で決める
- `usecase-list`: 始まりから失敗した時までを、場面ごとに決める
- `scenario-flow`: どの画面をどの順に通るかを見る

## 読む

### `scenarios.show`

シナリオ 1 つと、使う場面、境界の案、決めた事、証拠、画面の流れ。段は `read`。使うパーツ: `evidence-list`、`scenario-body`、`scenario-flow`、`usecase-list`

今の口: `GET /api/projects/:project/ux-design/scenarios/:id/workspace`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `workspace.canvas` | 組 | 必ず |
| `workspace.canvas.frames` | 並び | 必ず |
| `workspace.canvas.frames[].description` | 文字 | 必ず |
| `workspace.canvas.frames[].id` | 文字 | 必ず |
| `workspace.canvas.frames[].name` | 文字 | 必ず |
| `workspace.canvas.frames[].scene_ref` | 組 | 無い時がある |
| `workspace.canvas.frames[].scene_ref.layout_id` | 文字 | 無い時がある |
| `workspace.canvas.frames[].states` | 並び | 必ず |
| `workspace.canvas.frames[].states[].condition` | 文字 | 必ず |
| `workspace.canvas.frames[].states[].content` | 文字 | 必ず |
| `workspace.canvas.frames[].states[].id` | 文字 | 必ず |
| `workspace.canvas.frames[].states[].name` | 文字 | 必ず |
| `workspace.canvas.revision` | 整数 | 必ず |
| `workspace.canvas.transitions[].from.frame_id` | 文字 | 必ず |
| `workspace.canvas.transitions[].id` | 文字 | 必ず |
| `workspace.canvas.transitions[].label` | 文字 | 必ず |
| `workspace.canvas.transitions[].trigger` | 文字 | 必ず |
| `workspace.evidence[].id` | 文字 | 必ず |
| `workspace.evidence[].isStale` | 真偽 | 必ず |
| `workspace.evidence[].kind` | `implementation` `test` `anatomia` `manual` | 必ず |
| `workspace.evidence[].recordedAt` | ISO 8601 の時刻 | 必ず |
| `workspace.evidence[].sourceProjectKey` | 文字 | 必ず |
| `workspace.evidence[].sourceRef` | 文字 | 必ず |
| `workspace.evidence[].sourceRevision` | 文字 | 必ず |
| `workspace.evidence[].status` | 文字 | 必ず |
| `workspace.scenario.actor` | 文字 | 必ず |
| `workspace.scenario.category` | `gameplay` `expression` | 必ず |
| `workspace.scenario.context` | 文字 | 必ず |
| `workspace.scenario.experience` | 文字 | 必ず |
| `workspace.scenario.goal` | 文字 | 必ず |
| `workspace.scenario.name` | 文字 | 必ず |
| `workspace.scenario.revision` | 整数 | 必ず |
| `workspace.scenario.sourceProjectKey` | 文字 (空あり) | 必ず |
| `workspace.scenario.status` | `draft` `reviewed` | 必ず |
| `workspace.scenario.successOutcome` | 文字 | 必ず |
| `workspace.scenario.visualDirection` | 文字 | 必ず |
| `workspace.useCases[].failureOutcomes` | 文字の並び | 必ず |
| `workspace.useCases[].id` | 文字 | 必ず |
| `workspace.useCases[].interruptionRecovery` | 文字 | 必ず |
| `workspace.useCases[].ordinal` | 整数 | 必ず |
| `workspace.useCases[].preconditions` | 文字の並び | 必ず |
| `workspace.useCases[].revision` | 整数 | 必ず |
| `workspace.useCases[].successOutcome` | 文字 | 必ず |
| `workspace.useCases[].title` | 文字 | 必ず |
| `workspace.useCases[].trigger` | 文字 | 必ず |
| `workspace.useCases[].userIntent` | 文字 | 必ず |

1 件も無い時: 「使う場面はまだありません。」、「画面はまだありません。下で、登録したシーンから足せます。」、「証拠はまだありません。」、「使う場面がまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_canvas_not_found`: このシナリオの画面の流れが見つかりません。

### `layouts.list`

登録したシーン。段は `read`。使うパーツ: `scenario-flow`

今の口: `GET /api/projects/:project/layouts`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items` | 並び | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].name` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。

## 行う

### `scenarios.update`

シナリオを直す。段は `write`。使うパーツ: `scenario-body`

今の口: `PATCH /api/projects/:project/ux-design/scenarios/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `category` | `gameplay` `expression` | 任意 | 入力欄「分け方」 |
| `name` | 文字、200 文字まで | 任意 | 入力欄「名前」 |
| `actor` | 文字、500 文字まで | 任意 | 入力欄「体験する人」 |
| `context` | 文字、4000 文字まで | 任意 | 入力欄「どんな時に」 |
| `goal` | 文字、4000 文字まで | 任意 | 入力欄「やりたい事 (流れに沿って)」 |
| `experience` | 文字、4000 文字まで | 任意 | 入力欄「つながる体験」 |
| `successOutcome` | 文字、4000 文字まで | 任意 | 入力欄「どうなれば成功か」 |
| `visualDirection` | 文字、16000 文字まで | 任意 | 入力欄「シーン全体の表現の指示」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.one.workspace.scenario.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `scenario_experience_required`: つながる体験を書いてください。
- `scenario_visual_direction_required`: 表現のシナリオには、表現の指示が要ります。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_scenario_revision_conflict`: ほかの人が先にシナリオを変えました。新しい中身を確かめてください。

### `usecases.save`

使う場面を足すか直す。前提と失敗は、1 行に 1 つ書く。段は `write`。使うパーツ: `usecase-list`

**Praeforma (C++) に、まだ口が無い。** 今の口は、前提と失敗した時を文字の並びで受ける。入力欄は並びを作れないので、文で受けて行で分ける。 想定する口: `POST・PATCH /api/projects/:project/ux-design/scenarios/:scenario/use-cases`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `title` | 文字、200 文字まで | 必須 | 入力欄「名前」 |
| `userIntent` | 文字、4000 文字まで | 必須 | 入力欄「人がしたい事」 |
| `trigger` | 文字、2000 文字まで | 必須 | 入力欄「始まるきっかけ」 |
| `preconditions` | 文字、8000 文字まで | 任意 | 入力欄「前もって要る事」 |
| `successOutcome` | 文字、4000 文字まで | 必須 | 入力欄「うまくいった時」 |
| `failureOutcomes` | 文字、8000 文字まで | 任意 | 入力欄「うまくいかない時」 |
| `interruptionRecovery` | 文字、4000 文字まで | 任意 | 入力欄「途中で止まった後の戻り方」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `scenario` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `id` | 文字、40 文字まで | 任意 | `{id}` |
| `expectedRevision` | 整数 | 任意 | `{revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_use_case_revision_conflict`: ほかの人が先に使う場面を変えました。新しい中身を確かめてください。

### `scenarios.scene`

シナリオの画面に、登録したシーンを使う。段は `write`。使うパーツ: `scenario-flow`

**Praeforma (C++) に、まだ口が無い。** 今の口は、画面の流れの全体を 1 度に入れ替える。 想定する口: `PUT /api/projects/:project/ux-design/scenarios/:scenario/canvas`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `layout` | 文字、40 文字まで | 必須 | 入力欄「シーン」 |
| `frame` | 文字、120 文字まで | 任意 | 入力欄「付ける画面」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `scenario` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `expected_revision` | 整数 | 必須 | `{$reads.one.workspace.canvas.revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_canvas_revision_conflict`: ほかの人が先に画面の流れを変えました。新しい中身を確かめてください。
- `scenario_scene_not_in_project`: このシーンは、このプロジェクトにありません。

frame は、付ける先の画面。無ければ新しい画面として足す。

### `evidence.add`

証拠を残す。どの版のシナリオに対する物かも残る。段は `write`。使うパーツ: `evidence-list`

今の口: `POST /api/projects/:project/ux-design/scenarios/:scenario/evidence`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `kind` | `implementation` `test` `anatomia` `manual` | 必須 | 入力欄「種類」 |
| `sourceProjectKey` | 文字、100 文字まで | 必須 | 入力欄「出どころのプロジェクト」 |
| `sourceRevision` | 文字、500 文字まで | 必須 | 入力欄「コードか仕様の版」 |
| `sourceRef` | 文字、2000 文字まで | 必須 | 入力欄「動かない指し方」 |
| `status` | 文字、100 文字まで | 必須 | 入力欄「状態」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `scenario` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `targetKind` | `scenario` `use_case` `proposal` | 必須 | `scenario`、`use_case` |
| `expectedScenarioRevision` | 整数 | 必須 | `{$reads.one.workspace.scenario.revision}` |
| `targetId` | 文字 | 必須 | `{$props.id}`、`{id}` |
| `expectedUseCaseRevision` | 整数 (空あり) | 任意 | `{revision}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `ux_scenario_not_found`: このシナリオは見つかりません。
- `ux_scenario_revision_conflict`: ほかの人が先にシナリオを変えました。新しい中身を確かめてください。
- `ux_use_case_revision_conflict`: ほかの人が先に使う場面を変えました。新しい中身を確かめてください。
- `evidence_target_mismatch`: 証拠を付ける相手が、このシナリオにありません。
- `ux_evidence_already_recorded`: 同じ証拠が、もう残っています。

## 移る先

`#boundaries`、`#scenarios`、`/projects/{$props.project}/ux-design?scenario={$props.id}`
