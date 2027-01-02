# 足すとよいドメイン (`domain-ideas`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#domain-ideas`

受け取る値 (`#domain-ideas?名前=値`): `project`

必須パーツ:

- `domain-candidates`: 仕様の中で抜けている仕事のまとまりに気づく

## 読む

### `domains.scan`

仕様と断片を調べ、比べるコアドメインと、まだ登録していないドメインを出す。段は `read`。使うパーツ: `domain-candidates`

今の口: `GET /api/projects/:project/domain-proposals`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `includeAnatomia` | 文字 | 任意 | `{$state.code}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `material.includesAnatomia` | 真偽 | 必ず |
| `material.registered[].description` | 文字 (空あり) | 必ず |
| `material.registered[].id` | 文字 | 必ず |
| `material.registered[].kind` | `core` `business` (空あり) | 必ず |
| `material.registered[].name` | 文字 | 必ず |
| `material.registered[].value` | 文字 | 必ず |
| `material.sources` | 並び | 必ず |
| `material.unregistered[].description` | 文字 (空あり) | 必ず |
| `material.unregistered[].name` | 文字 | 必ず |

1 件も無い時: 「コアドメインがありません。先に登録してください。」、「ありません。」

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

includeAnatomia は文字の true の時だけ、コード側も照らす。オーナーとプランナーだけが読める。

## 行う

### `domains.propose`

AI に、足すとよいビジネスドメインの候補を作らせる。段は `human`。行う前に確かめる。使うパーツ: `domain-candidates`

今の口: `POST /api/projects/:project/domain-proposals`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `includeAnatomia` | 真偽 | 必須 | `{$reads.scan.material.includesAnatomia}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `candidates[].coreComparisons[].coreId` | 文字 | 必ず |
| `candidates[].coreComparisons[].difference` | 文字 | 必ず |
| `candidates[].coreComparisons[].relationship` | 文字 | 必ず |
| `candidates[].name` | 文字 | 必ず |
| `candidates[].responsibility` | 文字 | 必ず |
| `candidates[].sourceRefs` | 文字の並び | 必ず |
| `candidates[].value` | 文字 | 必ず |
| `material.registered[].id` | 文字 | 必ず |
| `material.registered[].name` | 文字 | 必ず |
| `material.sources[].content` | 文字 | 必ず |
| `material.sources[].ref` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `invalid_domain_proposal_input`: 調べ方の指定が正しくありません。
- `domain_proposal_busy`: 別の候補を出している途中です。終わってから行ってください。
- `core_domain_required`: 比べるコアドメインがありません。先に登録してください。
- `domain_material_too_large`: 仕様と断片が多すぎて、AI に渡せません。
- `invalid_domain_proposal`: AI の返事が使えませんでした。もう一度行ってください。
- `anatomia_repo_unset`: コード解析のリポを、まだ決めていません。
- `anatomia_unconfigured`: コード解析のつなぐ先が、サーバに設定されていません。
- `anatomia_unreachable`: コード解析につながりません。
- `anatomia_failed`: コード解析から読めませんでした。

AI の側の断りの語は、頼み方 (モデルの道) で頭に付く語が変わるので、ここには書き切れていない。

### `domains.create`

ドメインを登録する。段は `write`。使うパーツ: `domain-candidates`

今の口: `POST /api/projects/:project/domains`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `name` | 文字、200 文字まで | 必須 | `{name}` |
| `description` | 文字、2000 文字まで | 任意 | `{responsibility}` |
| `definition` | 組 | 任意 | `{"kind":"business","value":"{value}"}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `domain_required`: ドメインを 1 つ以上選んでください。
- `domain_not_available`: 選んだドメインは、もう使えません。
- `domain_name_exists`: 同じ名前のドメインがあります。

## 移る先

`#domains`
