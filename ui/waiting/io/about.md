# 概要 (`about`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#about`

受け取る値 (`#about?名前=値`): `project`

必須パーツ:

- `members`: だれがどの役割で入っているかを確かめる
- `domain-todos`: ドメインの決めていない所を見つけて、片づけに行く

## 読む

### `projects.show`

プロジェクト 1 つ。段は `read`。使うパーツ: `project-head`

今の口: `GET /api/projects/:project`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `project.description` | 文字 (空あり) | 必ず |
| `project.name` | 文字 | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `not_found`: 見つかりません。ほかの人が消したかもしれません。

### `members.list`

メンバーと役割。段は `read`。使うパーツ: `members`

今の口: `GET /api/projects/:project/members`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].displayName` | 文字 (空あり) | 必ず |
| `items[].id` | 文字 | 必ず |
| `items[].joinedAt` | ISO 8601 の時刻 | 必ず |
| `items[].role` | `owner` `planner` `designer` `programmer` `reviewer` `viewer` | 必ず |
| `items[].userId` | 文字 | 必ず |

1 件も無い時: 「メンバーはいません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。

### `todos.domains`

コアドメインとビジネスドメインのつながりで、まだ決めていない所。段は `read`。使うパーツ: `domain-todos`

今の口: `GET /api/projects/:project/ux-design/definition-todos`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `items[].domainId` | 文字 (空あり) | 必ず |
| `items[].evidence` | 文字 | 必ず |
| `items[].kind` | `missing-core` `unclassified-domain` `unlinked-business` `empty-core` | 必ず |
| `items[].name` | 文字 | 必ず |
| `items[].ref` | 文字 | 必ず |

1 件も無い時: 「まだ決めていない所はありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。

### `notion.show`

Notion のタスクボードとの同期の設定と、前の結果。段は `read`。使うパーツ: `notion-sync`

今の口: `GET /api/projects/:project/notion-sync`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `config` | 組 (空あり) | 必ず |
| `config.autoSync` | 真偽 | 無い時がある |
| `config.dataSourceId` | 文字 | 無い時がある |
| `config.team` | 文字 | 無い時がある |
| `lastRunAt` | ISO 8601 の時刻 (空あり) | 必ず |
| `lastStatus` | 文字 | 必ず |
| `periodicEnabled` | 真偽 | 必ず |
| `retryAt` | ISO 8601 の時刻 (空あり) | 必ず |
| `tokenConfigured` | 真偽 | 必ず |
| `uncertain` | 並び | 必ず |
| `uncertain[].entityId` | 文字 | 必ず |
| `uncertain[].kind` | `spec` `sprint` `disposition` | 必ず |
| `uncertain[].pageId` | 文字 (空あり) | 必ず |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `project_not_found`: このプロジェクトは見つかりません。
- `spec_version_conflict`: ほかの人が先に仕様を変えました。新しい中身を確かめてから、もう一度行ってください。

オーナーとプランナーだけが読める。

## 行う

### `notion.run`

Notion との同期を今すぐ行う。Notion に書き込む。段は `human`。行う前に確かめる。使うパーツ: `notion-sync`

今の口: `POST /api/projects/:project/notion-sync/run`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `held` | 整数 | 無い時がある |
| `imported` | 整数 | 無い時がある |
| `published` | 整数 | 無い時がある |
| `rejectedStatus` | 整数 (空あり) | 無い時がある |
| `reported` | 整数 | 無い時がある |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `notion_board_unconfigured`: つなぐボードをまだ決めていません。
- `notion_token_unconfigured`: サーバに Notion の鍵がありません。
- `notion_sync_busy`: 同期の途中です。少し待ってください。
- `notion_rate_limited`: Notion の回数の上限に当たりました。時間をおいてください。
- `notion_rejected`: Notion が断りました。つなぐ先と権限を確かめてください。
- `notion_outcome_uncertain`: Notion の返事を確かめられませんでした。次の同期で照らします。
- `notion_sync_failed`: 同期に失敗しました。
- `project_not_found`: このプロジェクトは見つかりません。

### `notion.save`

同期する相手のボードとチームを決める。段は `human`。行う前に確かめる。使うパーツ: `notion-sync`

今の口: `PUT /api/projects/:project/notion-sync`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `dataSourceId` | 文字 | 必須 | 入力欄「ボードの番号 (データソース ID)」 |
| `team` | 文字、100 文字まで | 必須 | 入力欄「チームの名前」 |
| `autoSync` | 真偽 | 必須 | 入力欄「決まった時間ごとに同期する」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `invalid_notion_settings`: ボードの番号とチームの名前を確かめてください。
- `notion_board_team_in_use`: このボードとチームは、ほかのプロジェクトが使っています。
- `project_not_found`: このプロジェクトは見つかりません。

## 移る先

`#domain`、`#project`
