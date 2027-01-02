# 実装の依頼 (`handoff`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#handoff`

受け取る値 (`#handoff?名前=値`): `project`、`kind`、`id`、`name`

必須パーツ:

- `handoff-list`: 頼んだ実装が終わったか、失敗していないかを知る

## 読む

### `handoff.list`

AI に頼んだ実装の進み。段は `read`。使うパーツ: `handoff-list`

今の口: `GET /api/projects/:project/cc/status`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `configured` | 真偽 | 必ず |
| `links[].ccId` | 文字 | 必ず |
| `links[].createdAt` | ISO 8601 の時刻 | 必ず |
| `links[].id` | 文字 | 必ず |
| `links[].lastSyncedAt` | ISO 8601 の時刻 (空あり) | 必ず |
| `links[].status` | `queued` `running` `done` `failed` | 必ず |
| `links[].targetKind` | `spec` `layout` `transition` | 必ず |

1 件も無い時: 「頼んだ実装はありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。

## 行う

### `handoff.send`

画面か遷移の実装を、AI の作業として頼む。段は `human`。行う前に確かめる。使うパーツ: `handoff-send`

今の口: `POST /api/projects/:project/cc/send`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `note` | 文字、4000 文字まで | 任意 | 入力欄「相手に伝える事」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `target_kind` | `spec` `layout` `transition` | 必須 | `{$props.kind}` |
| `target_id` | 文字 | 必須 | `{$props.id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `project_not_found`: このプロジェクトは見つかりません。
- `target_not_found`: 相手が見つかりません。
- `anatomia_domain_required`: 先に、ドメインをコードのドメインにつないでください。
- `cc_unconfigured`: 頼む先が、サーバに設定されていません。
- `cc_unreachable`: 頼む先につながりません。
- `cc_failed`: 頼む先が断りました。
- `cc_bad_payload`: 頼む先の返事が読めませんでした。
- `cc_template_required`: 頼み方の型が、サーバに設定されていません。
- `cc_prompt_too_long`: 伝える事が長すぎます。

### `handoff.sync`

頼んだ作業の進みを、相手に聞き直す。段は `write`。使うパーツ: `handoff-list`

今の口: `POST /api/projects/:project/cc/sync`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `updated` | 整数 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `cc_unconfigured`: 頼む先が、サーバに設定されていません。

## 移る先

`#flow`、`#project`
