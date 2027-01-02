# コードのドメイン (`code-domains`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#code-domains`

受け取る値 (`#code-domains?名前=値`): `project`

必須パーツ:

- `code-tie`: 設計のドメインが、コードのどこに当たるかをつなぐ

## 読む

### `projects.show`

プロジェクト 1 つ。段は `read`。使うパーツ: `code-repo`

今の口: `GET /api/projects/:project`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `project.anatomiaRepo` | 文字 (空あり) | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。

### `domains.code`

コード解析で見つかったドメインと、登録したドメインとの照らし合わせ。段は `read`。使うパーツ: `code-tie`

今の口: `GET /api/projects/:project/anatomia/domains`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `catalog` | 並び | 必ず |
| `catalog[].description` | 文字 (空あり) | 必ず |
| `catalog[].implementorCount` | 整数 | 必ず |
| `catalog[].name` | 文字 | 必ず |
| `matches[].anatomia_domain` | 文字 (空あり) | 必ず |
| `matches[].candidates` | 文字の並び | 必ず |
| `matches[].domain_id` | 文字 | 必ず |
| `matches[].exact` | 文字 (空あり) | 必ず |
| `matches[].linked` | 真偽 | 必ず |
| `matches[].name` | 文字 | 必ず |
| `repo` | 文字 | 必ず |

1 件も無い時: 「ドメインがありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `anatomia_repo_unset`: コード解析のリポを、まだ決めていません。
- `bad_anatomia_repo`: コード解析のリポの名前が正しくありません。
- `anatomia_project_not_found`: コード解析の側に、このリポがありません。
- `anatomia_unconfigured`: コード解析のつなぐ先が、サーバに設定されていません。
- `anatomia_unreachable`: コード解析につながりません。
- `anatomia_failed`: コード解析から読めませんでした。
- `anatomia_bad_payload`: コード解析の返事が読めませんでした。

## 行う

### `projects.repo`

プロジェクトにつなぐ、コード解析のリポを決める。段は `human`。行う前に確かめる。使うパーツ: `code-repo`

今の口: `PATCH /api/projects/:project`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `anatomia_repo` | 文字 (空あり) | 任意 | 入力欄「リポの名前」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。

同じ口で、名前、説明、動く所、初めのシーンも変えられる。今の画面で変えるのはリポだけ。

### `domains.match`

名前が同じドメインを、コード側のドメインへまとめてつなぐ。段は `write`。行う前に確かめる。使うパーツ: `code-tie`

今の口: `POST /api/projects/:project/anatomia/match`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `linked` | 並び | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `anatomia_repo_unset`: コード解析のリポを、まだ決めていません。
- `bad_anatomia_repo`: コード解析のリポの名前が正しくありません。
- `anatomia_project_not_found`: コード解析の側に、このリポがありません。
- `anatomia_unconfigured`: コード解析のつなぐ先が、サーバに設定されていません。
- `anatomia_unreachable`: コード解析につながりません。
- `anatomia_failed`: コード解析から読めませんでした。
- `anatomia_bad_payload`: コード解析の返事が読めませんでした。

### `domains.tie`

ドメイン 1 つを、コード側のドメインにつなぐか、外す。段は `write`。使うパーツ: `code-tie`

今の口: `PATCH /api/projects/:project/domains/:id`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `id` | 文字、40 文字まで | 必須 | `{domain_id}` |
| `anatomia_domain` | 文字 (空あり) | 必須 | `{exact}`、`null`、入力欄「コード側のドメイン」 |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。

同じ口で、名前や色も変えられる。今の画面で変えるのは、コード側とのつながりだけ。

## 移る先

`#domains`
