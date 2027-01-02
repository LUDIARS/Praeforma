# データの集まりの中身 (`data-set`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#data-set`

受け取る値 (`#data-set?名前=値`): `project`、`id`

必須パーツ:

- `data-set-body`: 1 つずつの項目の型、保存先、読める人を決める

## 読む

### `data.show`

データの設計と、確かめる所。段は `read`。使うパーツ: `data-set-body`

今の口: `GET /api/projects/:project/data-design`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `snapshot.definition.datasets[].authority` | 文字 | 必ず |
| `snapshot.definition.datasets[].cardinality` | `per_user` `collection` | 必ず |
| `snapshot.definition.datasets[].fields` | 並び | 必ず |
| `snapshot.definition.datasets[].fields[].description` | 文字 | 必ず |
| `snapshot.definition.datasets[].fields[].id` | 文字 | 必ず |
| `snapshot.definition.datasets[].fields[].name` | 文字 | 必ず |
| `snapshot.definition.datasets[].fields[].personalData` | 真偽 | 必ず |
| `snapshot.definition.datasets[].fields[].primaryKey` | 真偽 | 必ず |
| `snapshot.definition.datasets[].fields[].protection` | `undecided` `required` `not_required` | 必ず |
| `snapshot.definition.datasets[].fields[].protectionNote` | 文字 | 必ず |
| `snapshot.definition.datasets[].fields[].readAccess` | 文字 | 必ず |
| `snapshot.definition.datasets[].fields[].required` | 真偽 | 必ず |
| `snapshot.definition.datasets[].fields[].retention` | 文字 | 必ず |
| `snapshot.definition.datasets[].fields[].storage.column` | 文字 | 無い時がある |
| `snapshot.definition.datasets[].fields[].storage.field` | 文字 | 無い時がある |
| `snapshot.definition.datasets[].fields[].storage.kind` | `unassigned` `cernere_profile` `cernere_project` `service_db` `local` `object_storage` | 必ず |
| `snapshot.definition.datasets[].fields[].storage.location` | 文字 | 無い時がある |
| `snapshot.definition.datasets[].fields[].type` | `text` `integer` `bigint` `decimal` `boolean` `date` `timestamp` `json` `uuid` `binary` | 必ず |
| `snapshot.definition.datasets[].fields[].writeAccess` | 文字 | 必ず |
| `snapshot.definition.datasets[].id` | 文字 | 必ず |
| `snapshot.definition.datasets[].kind` | `master` `user` | 必ず |
| `snapshot.definition.datasets[].label` | 文字 | 必ず |
| `snapshot.definition.datasets[].name` | 文字 | 必ず |
| `snapshot.definition.datasets[].purpose` | 文字 | 必ず |
| `snapshot.revision` | 整数 | 必ず |

1 件も無い時: 「このデータの集まりは見つかりません。」、「項目はまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `data_design_invalid_storage`: 残っている設計が読めません。

## 行う

### `data.sets-save`

データの集まりを足すか直す。段は `write`。使うパーツ: `data-set-body`

**Praeforma (C++) に、まだ口が無い。** 今の口は、設計の全体を 1 度に入れ替える。画面が組み立て、確かめてから送っている。 想定する口: `PUT /api/projects/:project/data-design`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `label` | 文字、200 文字まで | 任意 | 入力欄「見せる名前」 |
| `name` | 文字、63 文字まで | 必須 | 入力欄「名前 (英数字)」 |
| `purpose` | 文字、4000 文字まで | 任意 | 入力欄「何のためか」 |
| `kind` | `master` `user` | 必須 | 入力欄「分類」 |
| `cardinality` | `per_user` `collection` | 必須 | 入力欄「行の数」 |
| `authority` | 文字、500 文字まで | 任意 | 入力欄「だれが正しい値を持つか」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.data.snapshot.revision}` |
| `id` | 文字 | 任意 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_data_design`: 設計の値を確かめてください。名前は英小文字、数字、_ だけです。
- `data_design_revision_conflict`: ほかの人が先に設計を変えました。新しい中身を確かめてください。
- `dataset_not_found`: このデータの集まりは見つかりません。

### `data.sets-remove`

データの集まりを、中の項目と一緒に消す。ほかからの参照も外れる。段は `human`。行う前に確かめる。使うパーツ: `data-set-body`

**Praeforma (C++) に、まだ口が無い。** 今の口は、設計の全体を 1 度に入れ替える。画面が組み立て、確かめてから送っている。 想定する口: `PUT /api/projects/:project/data-design`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.data.snapshot.revision}` |
| `id` | 文字 | 必須 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_data_design`: 設計の値を確かめてください。名前は英小文字、数字、_ だけです。
- `data_design_revision_conflict`: ほかの人が先に設計を変えました。新しい中身を確かめてください。
- `dataset_not_found`: このデータの集まりは見つかりません。

### `data.fields-save`

項目を足すか直す。段は `write`。使うパーツ: `data-set-body`

**Praeforma (C++) に、まだ口が無い。** 今の口は、設計の全体を 1 度に入れ替える。画面が組み立て、確かめてから送っている。 想定する口: `PUT /api/projects/:project/data-design`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `name` | 文字、63 文字まで | 必須 | 入力欄「項目の名前 (英数字)」 |
| `type` | `text` `integer` `bigint` `decimal` `boolean` `date` `timestamp` `json` `uuid` `binary` | 必須 | 入力欄「型」 |
| `required` | 真偽 | 任意 | 入力欄「必ず要る」 |
| `primaryKey` | 真偽 | 任意 | 入力欄「行を見分ける項目」 |
| `description` | 文字、4000 文字まで | 任意 | 入力欄「説明」 |
| `personalData` | 真偽 | 任意 | 入力欄「その人の個人の情報」 |
| `protection` | `undecided` `required` `not_required` | 必須 | 入力欄「守るか」 |
| `protectionNote` | 文字、2000 文字まで | 任意 | 入力欄「守り方と訳」 |
| `readAccess` | 文字、2000 文字まで | 任意 | 入力欄「読める人」 |
| `writeAccess` | 文字、2000 文字まで | 任意 | 入力欄「書ける人」 |
| `retention` | 文字、2000 文字まで | 任意 | 入力欄「残す長さと消し方」 |
| `storageKind` | `unassigned` `cernere_profile` `cernere_project` `service_db` `local` `object_storage` | 任意 | 入力欄「保存先」 |
| `storagePlace` | 文字、500 文字まで | 任意 | 入力欄「保存先の名前」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.data.snapshot.revision}` |
| `set` | 文字 | 必須 | `{$up.id}`、`{id}` |
| `id` | 文字 | 任意 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_data_design`: 設計の値を確かめてください。名前は英小文字、数字、_ だけです。
- `data_design_revision_conflict`: ほかの人が先に設計を変えました。新しい中身を確かめてください。
- `dataset_not_found`: このデータの集まりは見つかりません。

### `data.fields-remove`

項目を消す。ほかからの参照も外れる。段は `human`。行う前に確かめる。使うパーツ: `data-set-body`

**Praeforma (C++) に、まだ口が無い。** 今の口は、設計の全体を 1 度に入れ替える。画面が組み立て、確かめてから送っている。 想定する口: `PUT /api/projects/:project/data-design`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `expectedRevision` | 整数 | 必須 | `{$reads.data.snapshot.revision}` |
| `set` | 文字 | 必須 | `{$up.id}` |
| `id` | 文字 | 必須 | `{id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_data_design`: 設計の値を確かめてください。名前は英小文字、数字、_ だけです。
- `data_design_revision_conflict`: ほかの人が先に設計を変えました。新しい中身を確かめてください。
- `dataset_not_found`: このデータの集まりは見つかりません。

## 移る先

`#data`
