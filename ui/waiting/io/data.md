# データ設計 (`data`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

残すデータの項目、保存先、守り方を決めます。本物のデータは入れません。

開く所: `#data`

受け取る値 (`#data?名前=値`): `project`

必須パーツ:

- `data-issues`: 設計の誤りと、個人の情報の守り忘れに気づく
- `data-sets`: 何をどこに残すかを、まとまりごとに決める

## 読む

### `data.show`

データの設計と、確かめる所。段は `read`。使うパーツ: `data-issues`、`data-sets`

今の口: `GET /api/projects/:project/data-design`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `canEdit` | 真偽 | 必ず |
| `issues[].message` | 文字 | 必ず |
| `issues[].path` | 文字 | 必ず |
| `issues[].severity` | `error` `warning` | 必ず |
| `snapshot.definition.datasets[].cardinality` | `per_user` `collection` | 必ず |
| `snapshot.definition.datasets[].fields` | 並び | 必ず |
| `snapshot.definition.datasets[].id` | 文字 | 必ず |
| `snapshot.definition.datasets[].kind` | `master` `user` | 必ず |
| `snapshot.definition.datasets[].label` | 文字 | 必ず |
| `snapshot.definition.datasets[].name` | 文字 | 必ず |
| `snapshot.definition.datasets[].purpose` | 文字 | 必ず |
| `snapshot.revision` | 整数 | 必ず |
| `snapshot.updatedAt` | ISO 8601 の時刻 (空あり) | 必ず |

1 件も無い時: 「直す所は見つかりませんでした。」、「データの集まりはまだありません。何を残すかを、項目から決めます。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `data_design_invalid_storage`: 残っている設計が読めません。

## 行う

### `data.sets-save`

データの集まりを足すか直す。段は `write`。使うパーツ: `data-sets`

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

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_data_design`: 設計の値を確かめてください。名前は英小文字、数字、_ だけです。
- `data_design_revision_conflict`: ほかの人が先に設計を変えました。新しい中身を確かめてください。
- `dataset_not_found`: このデータの集まりは見つかりません。

## 移る先

`#data-set`、`#exports`、`#project`
