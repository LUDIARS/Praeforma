# スプリントの中身 (`sprint`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#sprint`

受け取る値 (`#sprint?名前=値`): `project`、`id`

必須パーツ:

- `sprint-body`: 入れた断片が実装されたかを 1 つずつ確かめる
- `sprint-rebuild`: まとまった断片を、変更ごとに採るか決めて仕様にする

## 読む

### `sprints.show`

スプリント 1 つと、中の断片。段は `read`。使うパーツ: `sprint-body`

今の口: `GET /api/projects/:project/spec-sprints/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `fragments[].content` | 文字 | 必ず |
| `fragments[].createdAt` | ISO 8601 の時刻 | 必ず |
| `fragments[].id` | 文字 | 必ず |
| `fragments[].implementationEvidence` | 文字 | 必ず |
| `fragments[].implementationState` | `unverified` `unimplemented` `implemented` | 必ず |
| `fragments[].reconstructed` | 真偽 | 必ず |
| `fragments[].revision` | 整数 | 必ず |
| `fragments[].source` | 文字 | 必ず |
| `sprint.counts.implemented` | 整数 | 必ず |
| `sprint.counts.reconstructed` | 整数 | 必ず |
| `sprint.counts.total` | 整数 | 必ず |
| `sprint.counts.unimplemented` | 整数 | 必ず |
| `sprint.counts.unverified` | 整数 | 必ず |
| `sprint.goal` | 文字 | 必ず |
| `sprint.stage` | `empty` `checking` `ready` `structured` | 必ず |
| `sprint.title` | 文字 | 必ず |

1 件も無い時: 「このスプリントに断片はありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `sprint_not_found`: このスプリントは見つかりません。

### `sprints.unassigned`

どのスプリントにも入っていない、未整理の断片。200 件まで。段は `read`。使うパーツ: `sprint-add`

今の口: `GET /api/projects/:project/spec-sprints/unassigned`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items` | 並び | 必ず |
| `items[].content` | 文字 | 必ず |
| `items[].id` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

### `rebuilds.review`

スプリントの体系化の案を、変更ごとの採否と一緒に読む。段は `read`。使うパーツ: `sprint-rebuild`

**Praeforma (C++) に、まだ口が無い。** 今の口は、案と資料を別々に返し、何番目の変更かも、どれを採らないと決めたかも持たない。選んだ物は画面のメモリにだけある。 想定する口: `GET /api/projects/:project/spec-versions/reconstructions/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `sprintId` | 文字、40 文字まで | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `proposal` | 組 (空あり) | 必ず |
| `proposal.accepted` | 整数 | 無い時がある |
| `proposal.changes[].before` | 文字 (空あり) | 無い時がある |
| `proposal.changes[].declined` | 真偽 | 無い時がある |
| `proposal.changes[].description` | 文字 | 無い時がある |
| `proposal.changes[].domain` | 文字 (空あり) | 無い時がある |
| `proposal.changes[].fragments` | 並び | 無い時がある |
| `proposal.changes[].fragments[].content` | 文字 | 無い時がある |
| `proposal.changes[].fragments[].id` | 文字 | 無い時がある |
| `proposal.changes[].index` | 整数 | 無い時がある |
| `proposal.changes[].isNew` | 真偽 | 無い時がある |
| `proposal.changes[].rationale` | 文字 | 無い時がある |
| `proposal.changes[].reason` | 文字 | 無い時がある |
| `proposal.changes[].title` | 文字 | 無い時がある |
| `proposal.declined` | 整数 | 無い時がある |
| `proposal.deferred` | 並び | 無い時がある |
| `proposal.deferred[].content` | 文字 | 無い時がある |
| `proposal.deferred[].fragmentId` | 文字 | 無い時がある |
| `proposal.deferred[].reason` | 文字 | 無い時がある |
| `proposal.id` | 文字 | 無い時がある |
| `proposal.next_version` | 文字 | 無い時がある |
| `proposal.rejected` | 並び | 無い時がある |
| `proposal.rejected[].content` | 文字 | 無い時がある |
| `proposal.rejected[].fragmentId` | 文字 | 無い時がある |
| `proposal.rejected[].reason` | 文字 | 無い時がある |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `sprint_not_found`: このスプリントは見つかりません。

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

### `sprints.remove`

断片をスプリントから外す。断片は消えない。段は `write`。使うパーツ: `sprint-body`

今の口: `DELETE /api/projects/:project/spec-sprints/:id/fragments/:fragment`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |
| `fragment` | 文字、40 文字まで | 必須 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `sprint_not_found`: このスプリントは見つかりません。
- `fragment_not_in_sprint`: この断片は、スプリントに入っていません。
- `fragment_already_structured`: もう体系化した断片は外せません。
- `spec_version_conflict`: ほかの人が先に仕様を変えました。新しい中身を確かめてから、もう一度行ってください。

### `sprints.add`

断片をスプリントに入れる。段は `write`。使うパーツ: `sprint-add`

今の口: `POST /api/projects/:project/spec-sprints/:id/fragments`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `fragmentIds` | 文字の並び | 必須 | 入力欄「入れる断片」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$props.id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_sprint_fragments`: 入れる断片を選んでください。200 件までです。
- `sprint_not_found`: このスプリントは見つかりません。
- `fragment_not_found`: この断片は見つかりません。
- `fragment_in_other_sprint`: ほかのスプリントに入っている断片があります。
- `spec_version_conflict`: ほかの人が先に仕様を変えました。新しい中身を確かめてから、もう一度行ってください。

### `rebuilds.make`

未整理の断片から、体系化の案を AI に作らせる。まだ反映はしない。段は `human`。行う前に確かめる。使うパーツ: `sprint-rebuild`

今の口: `POST /api/projects/:project/spec-versions/reconstructions`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `sprintId` | 文字、40 文字まで | 任意 | `{$props.id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `sprint_not_found`: このスプリントは見つかりません。
- `invalid_reconstruction_scope`: スプリントの指し方が正しくありません。
- `reconstruction_busy`: 別の案を作っている途中です。終わってから行ってください。
- `reconstruction_material_too_large`: 断片か仕様が多すぎます。スプリントに分けてください。
- `no_pending_fragments`: 整理していない断片がありません。
- `domain_required`: ドメインを 1 つ以上選んでください。
- `invalid_reconstruction_response`: AI の返事が使えませんでした。もう一度作ってください。

AI の側の断りの語は、頼み方で頭に付く語が変わるので、ここには書き切れていない。

### `rebuilds.mark`

体系化の案の変更 1 つを、採らない事にするか、採る事へ戻す。段は `write`。使うパーツ: `sprint-rebuild`

**Praeforma (C++) に、まだ口が無い。** 上と同じ。採否を案の側に持たせる。 想定する口: `POST /api/projects/:project/spec-versions/reconstructions/:id/marks`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `reason` | 文字、2000 文字まで | 任意 | 入力欄「採らない訳」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$reads.now.proposal.id}` |
| `index` | 整数 | 必須 | `{index}` |
| `declined` | 真偽 | 必須 | `true`、`false` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `reconstruction_not_found`: この案は見つかりません。
- `reconstruction_already_confirmed`: この案は、もう反映されています。
- `invalid_reconstruction_decision`: 採らない変更には、訳を書いてください。

採らない時は理由が要る。

### `rebuilds.apply`

採否を決めた体系化の案を、仕様へ反映する。段は `human`。行う前に確かめる。使うパーツ: `sprint-rebuild`

**Praeforma (C++) に、まだ口が無い。** 今の口 (decide) は、採らない変更の番号と理由の並びを受ける。画面が並びを作らなくて済むように、印を付けた案の番号だけを受ける。 想定する口: `POST /api/projects/:project/spec-versions/reconstructions/:id/decide`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{$reads.now.proposal.id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `reconstruction_not_found`: この案は見つかりません。
- `reconstruction_already_confirmed`: この案は、もう反映されています。
- `reconstruction_source_changed`: 案を作った後に、断片か仕様が変わりました。案を作り直してください。
- `reconstruction_no_changes`: 反映する変更がありません。
- `spec_version_conflict`: ほかの人が先に仕様を変えました。新しい中身を確かめてから、もう一度行ってください。

## 移る先

`#sprints`
