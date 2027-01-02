# 仕様の会話 (`talk`)

<!-- node ui/tools/build.mjs が作る。手で直さない -->

開く所: `#talk`

受け取る値 (`#talk?名前=値`): `project`、`kind` (初めは project)、`id` (初めは project)、`name`

必須パーツ:

- `talk-log`: 画面や遷移の細かい所を、話しながら決める
- `talk-ideas`: 話の中で出た仕様や遷移を、確かめて登録する

## 読む

### `talk.show`

仕様を決める会話。相手 (プロジェクト、画面、部品、遷移) ごとに 1 つ。段は `read`。使うパーツ: `talk-log`

今の口: `GET /api/projects/:project/conversations`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `target_kind` | `project` `domain` `layout` `object` `transition` | 必須 | `{$props.kind}` |
| `target_id` | 文字 | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `conversation` | 組 (空あり) | 必ず |
| `conversation.id` | 文字 | 無い時がある |
| `messages[].content` | 文字 | 必ず |
| `messages[].createdAt` | ISO 8601 の時刻 | 必ず |
| `messages[].id` | 文字 | 必ず |
| `messages[].role` | `user` `assistant` `system` | 必ず |

1 件も無い時: 「まだ話していません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `target_required`: 話す相手を選んでください。

### `talk.proposals`

AI の返事に付いた提案を、読める文で並べる。段は `read`。使うパーツ: `talk-ideas`

**Praeforma (C++) に、まだ口が無い。** 今の口の提案には、何番目かの番号が無い。仕様、遷移、部品で形も違い、画面が文にしている。 想定する口: `GET /api/projects/:project/conversations`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `target_kind` | `project` `domain` `layout` `object` `transition` | 必須 | `{$props.kind}` |
| `target_id` | 文字 | 必須 | `{$props.id}` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `conversation` | 文字 (空あり) | 必ず |
| `items[].applied` | 真偽 | 必ず |
| `items[].detail` | 文字 | 必ず |
| `items[].index` | 整数 | 必ず |
| `items[].key` | 文字 | 必ず |
| `items[].kind` | `spec` `transition` `object` | 必ず |
| `items[].message` | 文字 | 必ず |
| `items[].title` | 文字 | 必ず |

1 件も無い時: 「提案はまだありません。」

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `target_required`: 話す相手を選んでください。

## 行う

### `talk.start`

会話を始め、AI に返事を書かせる。段は `human`。行う前に確かめる。使うパーツ: `talk-log`

今の口: `POST /api/projects/:project/conversations`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `message` | 文字、8000 文字まで | 必須 | 入力欄「聞く事、頼む事」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `target_kind` | `project` `domain` `layout` `object` `transition` | 必須 | `{$props.kind}` |
| `target_id` | 文字 | 必須 | `{$props.id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `target_required`: 話す相手を選んでください。
- `llm_unavailable`: AI を呼べませんでした。
- `llm_failed`: AI が途中で止まりました。
- `llm_timeout`: AI の返事が、時間の中に来ませんでした。
- `llm_no_json`: AI の返事が読めませんでした。もう一度行ってください。
- `llm_bad_json`: AI の返事が読めませんでした。もう一度行ってください。

### `talk.send`

会話の続きを送り、AI に返事を書かせる。段は `human`。行う前に確かめる。使うパーツ: `talk-log`

今の口: `POST /api/projects/:project/conversations/:conversation/messages`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `message` | 文字、8000 文字まで | 必須 | 入力欄「聞く事、頼む事」 |
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `conversation` | 文字、40 文字まで | 必須 | `{$reads.talk.conversation.id}` |

答えの中身は使わない。行えたかどうかだけを見る。

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `conversation_not_found`: この会話は見つかりません。
- `llm_unavailable`: AI を呼べませんでした。
- `llm_failed`: AI が途中で止まりました。
- `llm_timeout`: AI の返事が、時間の中に来ませんでした。
- `llm_no_json`: AI の返事が読めませんでした。もう一度行ってください。
- `llm_bad_json`: AI の返事が読めませんでした。もう一度行ってください。

### `talk.apply`

AI の提案を、仕様、遷移、部品として登録する。段は `human`。行う前に確かめる。使うパーツ: `talk-ideas`

今の口: `POST /api/projects/:project/conversations/:conversation/messages/:message/apply`

| 渡す物 | 型 | 必須 | 中身 |
|---|---|---|---|
| `project` | 文字、40 文字まで | 必須 | `{$props.project}` |
| `conversation` | 文字、40 文字まで | 必須 | `{$reads.ideas.conversation}` |
| `message` | 文字、40 文字まで | 必須 | `{message}` |
| `indices` | 整数の並び | 必須 | `["{index}"]` |

| 受け取って使う欄 | 型 | 必ずあるか |
|---|---|---|
| `failed` | 組 (空あり) | 必ず |
| `failed.error` | 文字 | 無い時がある |

断り:

- `db_unavailable`: データベースにつながりません。
- `role_required`: この役割では行えません。
- `bad_body`: 書いた中身を確かめてください。足りない所か、長すぎる所があります。
- `conversation_not_found`: この会話は見つかりません。
- `message_not_found`: この返事は見つかりません。
- `not_assistant_message`: AI の返事だけを登録できます。

1 つずつの失敗は、断りではなく failed に入る。

## 移る先

`#flow`、`#project`
