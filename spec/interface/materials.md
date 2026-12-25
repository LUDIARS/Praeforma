---
title: 参照資料・指摘・アセットの API
type: interface
service: praeforma
domain: reference-materials
status: current
---

# 参照資料・指摘・アセットの API

project に付ける三つの物を定める。外の文書への参照 (`references`)、シーンや配置した物への指摘 (`feedback`)、
差し替え用の素材の記録 (`assets`) である。表の列と意味は [reference.md](../data/schema/reference.md)、
[feedback.md](../data/schema/feedback.md)、[asset.md](../data/schema/asset.md) にある。

各節に書いていない項目とエラーは [共通の決まり](api/README.md) に従う。口の `…` は `/api/projects/{pid}` を指す。
実装は `native/src/pf/areas/a09_references/`。

この領域で繰り返し使う形 (要求の項目は `snake_case`、応答の行は `camelCase`):

- 参照: `id, projectId, targetKind, targetId, kind, url, title, description, displayMode, ordinal, createdBy, createdAt, updatedAt`
- 指摘: `id, projectId, layoutId, objectId, layoutObjectId, scenePath, worldPosition, screenPosition, title, body, priority, category, state, labels, assigneeUserId, githubIssueNumber, createdBy, createdAt, updatedAt, resolvedAt`
- コメント: `id, feedbackId, userId, displayName, body, createdAt, updatedAt`
- 素材: `id, projectId, name, kind, mimeType, storageUrl, sizeBytes, checksumSha256, meta, uploadedBy, createdAt, updatedAt, deletedAt`

共通の決まりと違う点:

- 指摘の役割は [feedback.md](../data/schema/feedback.md) の「権限」に従う。
- 参照と指摘の書き込みは `audit_log` に残らない。素材の書き込みは残る。
- 書き込みは狭い本文の上限を持たず、全体の 16 MiB だけが効く。知らない項目は、拒否せずに捨てる。

`使う相手` の「Unity の拡張」は `Packages/jp.ludiars.praeforma` を指す。画面には参照と指摘の呼び出しの関数
(`web/src/lib/api.ts`) があるが、使っている所は見つからなかった。

## reference.list

| 項目 | 内容 |
|---|---|
| 目的 | Unity の拡張が、一つの対象に付いた参照を並び順に読む |
| 口 | `GET …/references?target_kind=&target_id=` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | Unity の拡張 (`Editor/Views/ReferenceView.cs`) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `target_kind` | 文字列 | 必須 | `domain`、`project`、`object`、`spec` |
| `target_id` | 文字列 | 必須 | 1 字以上。その project の対象の ID。`project` なら `{pid}` |

応答は `{ items }`。`ordinal`、作った時刻の順の全件で、上限もページも無い。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_query` | クエリの形が違う | 不可 | 要求を直す |
| 404 | `reference_target_not_found` | 対象が無い、消された、別の project の物 | 不可 | 対象を確かめる |

| 入力・状況 | 期待結果 |
|---|---|
| 参照の無いドメインを指す | `{ "items": [] }` |
| 別の project のドメインを指す | 404 `reference_target_not_found` |

## reference.create

| 項目 | 内容 |
|---|---|
| 目的 | Unity の拡張が、対象に外の文書への参照を付ける |
| 口 | `POST …/references` |
| 認可 | `owner`、`planner` |
| 副作用 | 参照を一つ足す。外へは繋がない |
| 使う相手 | Unity の拡張 (`Editor/Views/ReferenceView.cs`)。ただし今の形では受け付けられない ([下](#reference-create-と-unity)) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `target_kind`、`target_id` | 文字列 | 必須 | [`reference.list`](#referencelist) と同じ |
| `url` | 文字列 | 必須 | URL として読める物。**`http` と `https` には限らない** |
| `title` | 文字列 | 必須 | 1〜200 字 |
| `description` | 文字列か null | 任意 | 2000 字まで |
| `kind` | 文字列 | 任意 | `notion`、`confluence`、`google-docs`、`google-sheet`、`web`、`figma`、`github`。省くと `url` から決める |
| `display_mode` | 文字列 | 任意 | `link`、`webview`、`markdown`。既定は `link` |
| `ordinal` | 整数 | 任意 | 0 以上。既定は 0 |

応答は 201 `{ reference }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `reference_target_not_found` | 対象が無い、別の project の物 | 不可 | 対象を確かめる |

同じ要求を二度送ると、二つできる。

### reference create と Unity

Unity の拡張は `Origin` を付けないので、個人用モードでは 403 `local_origin_required` になる。複数人モードでも、選ばない `kind` を
空の文字列で送るので、400 `bad_body` になる (`JsonUtility` の動きからの推測。Unity では動かしていない)。

| 入力・状況 | 期待結果 |
|---|---|
| `kind` を省き、`url` に `figma.com` を含む | 201。`kind` は `figma` |
| `kind` に空の文字列を入れる | 400 `bad_body` |

## reference.delete

| 項目 | 内容 |
|---|---|
| 目的 | 参照を外す |
| 口 | `DELETE …/references/{rid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 参照の行を消す。戻せない。外の文書は変わらない |
| 使う相手 | 見つからなかった (Unity の拡張に関数はあるが、使っている所は無い) |

応答は `{ "ok": true }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | 参照が無い、別の project の物 | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ参照を二度消す | 二度目は 404 `not_found` |

## reference.content.read

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 参照が指す Notion、Google Docs、Confluence の文書の本文を、文字にして読む |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project のメンバーの利用者の証明 |
| 副作用 | なし。外の文書を読むだけで、Praeforma に保存しない |
| 使う相手 | 見つからなかった |
| `waitMs` | 1000 |
| `timeoutMs` | 40000。`fetch` の上限 30 秒に、変換と終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `false`。副作用が無いので、新しい `chain` でやり直してよい |
| `cancel` | `cooperative`。待っている外への要求を打ち切る |
| 同時に進める数 | サービス全体で 8。超えたら `CHAIN_BUSY` (今は上限が無い) |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `reference` | Id | 必須 | その project の参照。無ければ `PF_NOT_FOUND` |

### チェーンの形

```text
reference-content
└─ fetch        外の文書を読んで、文字にする
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `fetch` | - | 必須 | `httpStatus:整数, truncated:真偽` | 下の表。副作用は `none` | Notion、Google Docs、Confluence のどれか | 計っていない。上限 30 秒 (今は Notion と Google Docs が 300 秒、Confluence が 30 秒) |

| `error.kind` | `retryable` | 条件 | 今の HTTP |
|---|---|---|---|
| `kind-unsupported` | 偽 | `kind` が上の 3 つでない | 501 `not_supported_for_kind` |
| `source-unconfigured` | 偽 | token か接続先が設定されていない | 502 `fetch_failed` |
| `source-url-invalid` | 偽 | URL から文書の番号を読めない、Confluence の URL が設定した接続先でない | 502 `fetch_failed`、400 `confluence_page_id_required`、`confluence_origin_invalid`、403 `confluence_origin_not_allowed` |
| `source-refused` | 偽 | 相手が 4xx を返した (429 は真) | 502 `fetch_failed` |
| `source-failed` | 真 | 届かない、切れた、5xx、応答が 16 MiB を超える | 502 `fetch_failed` |
| `source-bad-output` | 偽 | 相手の応答の形が違う | 502 `fetch_failed` |

- 深さは 2、単位の数は 2。相手への要求は一度だけなので、これより細かく分けない。
- 外を待つ間は、DB の接続を持たない。
- 送り先は、Notion と Google Docs では決まった API だけ、Confluence では `CONFLUENCE_ORIGIN` だけで、参照の URL へは直接繋がない
  ([security-pf-boundaries.md](../feature/security-pf-boundaries.md))。

### 応答とエラー

| 項目 | 型 | 内容 |
|---|---|---|
| `kind` / `url` | 文字列 | 参照の値 |
| `title` | 文字列 | 相手の題名。Notion は題名を読まず、いつも `Notion document` |
| `markdown` | 文字列 | 本文。上限は 300,000 字とし、超えた分は切って `truncated` を真にする (今は上限が無い) |
| `truncated` | 真偽 | 本文の途中で切れているか (今は無い) |
| `fetchedAt` | 時刻 | 読んだ時刻 |

本文は書式の多くを落とす。Notion は最初の 100 ブロックだけで、入れ子の中は読まない。Google Docs は段落の文字だけ、Confluence は印を除いた文字だけになる。

要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) を使う。根の失敗は `child-failed` で、理由は `fetch` の `error.kind` で分かる。

### 状態と受け入れケース

固有の状態は無い。

| 入力・状況 | 期待結果 |
|---|---|
| Google Docs が 0.4 秒で答える | 1 秒以内に `succeeded`。push は無い |
| Notion が 5 秒かかる | 1 秒で `pending`。`fetch` が終わると push が届き、根が `succeeded` になる |
| 相手が 30 秒答えない | `fetch` は `failed` (`upstream-timed-out`)、根は `failed`。`effect` は `none` |
| `kind` が `figma` の参照 | `fetch` は `kind-unsupported` で `failed`。外へは繋がない |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `GET …/references/{rid}/content`。相手が答えるまで待ち、200 `{ kind, title, markdown, url, fetched_at }` を返す |
| 今のエラー | 400 `confluence_origin_invalid`、`confluence_page_id_required`、403 `confluence_origin_not_allowed`、404 `not_found`、501 `{ error: "not_supported_for_kind", kind, fallback_url }`、502 `{ error: "fetch_failed", message, fallback_url }`。501 と 502 は共通の形 (`detail`) ではなく、一番上に項目を並べる |
| 今の相手 | 見つからなかった |
| 変わること | 最長の待ちが 300 秒から 40 秒になる。失敗の理由が `message` の文ではなく `error.kind` で分かる。本文が切れたことが分かる |
| 並べて動かす間 | 呼ぶ相手が無いので、新しい口ができたら、人が許した後に今の口を消せる |

## feedback.list

| 項目 | 内容 |
|---|---|
| 目的 | Unity の拡張が、シーンや配置した物への指摘を新しい順に読む |
| 口 | `GET …/feedback` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | Unity の拡張 (`Editor/Views/FeedbackView.cs`) |

`limit`、`offset` は共通の決まりのとおり。ほかに、次の値で絞れる。空の値は、絞らないのと同じ。

| 項目 | 絞る列 |
|---|---|
| `layout` | `layoutId` |
| `object` | `objectId` |
| `layout_object` | `layoutObjectId` |
| `state` | `state` ([指摘の状態](#指摘の状態))。決めた値でなくても拒否せず、0 件になる |

応答は `{ items, total, limit, offset }` で、`total` は絞り込みに当たる全体の件数。並びは作った新しい順で、同じ時刻なら `id` の降順。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| `state=open` | 開いている指摘だけ |
| 指摘の無い project | 200 で `items` は空 |

## feedback.create

| 項目 | 内容 |
|---|---|
| 目的 | Unity の拡張が、シーンや配置した物に指摘を付ける |
| 口 | `POST …/feedback` |
| 認可 | `viewer` のほかの全役割 |
| 副作用 | 指摘を一つ足す |
| 使う相手 | Unity の拡張 (`Editor/Views/FeedbackView.cs`)。ただし今の形では受け付けられない ([下](#feedback-create-と-unity)) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `title` | 文字列 | 必須 | 1〜200 字 |
| `body` | 文字列か null | 任意 | 20000 字まで |
| `layout_id`、`object_id`、`layout_object_id` | 文字列か null | 任意 | 同じ project の対象の ID。**空の文字列は不可** |
| `scene_path` | 文字列か null | 任意 | 上限は無い |
| `world_position` | 数の配列か null | 任意 | ちょうど 3 個 |
| `screen_position` | 数の配列か null | 任意 | ちょうど 2 個 |
| `priority` | 文字列 | 任意 | `low`、`medium`、`high`、`critical`。既定は `medium` |
| `category` | 文字列 | 任意 | `bug`、`feature`、`improvement`、`question`、`spec-clarification`。既定は `question` |
| `labels` | 文字列の配列 | 任意 | 数と長さの上限は無い。既定は空 |

応答は 201 `{ feedback }`。`state` は `open` で始まる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `feedback_target_not_in_project` | シーン、物、配置のどれかが無い (空の文字列も同じ) | 不可 | 対象を確かめる |

同じ要求を二度送ると、二つできる。

### feedback create と Unity

Unity の拡張は `Origin` を付けないので、個人用モードでは 403 `local_origin_required` になる。複数人モードでも、入れていない配列と文字列を
空で送るので、`screen_position` の 400 `bad_body` か、`layout_id` の 400 `feedback_target_not_in_project` になる (`JsonUtility` の動きからの推測。Unity では動かしていない)。

| 入力・状況 | 期待結果 |
|---|---|
| `title` だけを送る | 201。`priority` は `medium`、`category` は `question` |
| `world_position` に 2 個の数を入れる | 400 `bad_body` |

## feedback.read

| 項目 | 内容 |
|---|---|
| 目的 | 指摘一つと、そのコメントを読む |
| 口 | `GET …/feedback/{fid}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | 見つからなかった (Unity の拡張に関数はあるが、使っている所は無い) |

応答は `{ feedback, comments }`。`comments` は古い順の全件で、上限もページも無い。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | 指摘が無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| コメントの無い指摘 | `comments` は空 |

## feedback.update

| 項目 | 内容 |
|---|---|
| 目的 | 指摘の内容、担当、状態を変える |
| 口 | `PATCH …/feedback/{fid}` |
| 認可 | 書いた人、`owner`、`planner`。状態を `open` か `in-progress` に変えることは `programmer` もできる。`resolved` と `wont-fix` にするのは `owner` と `planner` |
| 副作用 | 送った項目だけを書き、更新の時刻を進める |
| 使う相手 | 見つからなかった |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `title`、`body`、`priority`、`category`、`labels` | [`feedback.create`](#feedbackcreate) と同じ | 任意 | 同じ。`body` は null で消す |
| `state` | 文字列 | 任意 | `open`、`in-progress`、`resolved`、`wont-fix` |
| `assignee_user_id` | 文字列か null | 任意 | 利用者が居るかは見ない |

応答は `{ feedback }`。番号は取らないので、後から書いた方が残る。何も送らなくても 200 で、更新の時刻だけが進む。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 403 | `role_required` | 役割と書いた人の条件に合わない | 不可 | 権限のある人に頼む |
| 404 | `not_found` | 指摘が無い | 不可 | 一覧を読み直す |

### 指摘の状態

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| (無し) | `feedback.create` | 指摘を足す | `open` | 201 | 二度送ると二つできる |
| どれでも | `state` に `open` か `in-progress` | `resolvedAt` を null にする | 送った値 | `{ feedback }` | 可 |
| どれでも | `state` に `resolved` か `wont-fix` | `resolvedAt` に今の時刻を入れる | 送った値 | `{ feedback }` | 可。時刻は入れ直される |

順番の決まりは無く、どの状態からどの状態へも変えられる。消す操作は無い。

| 入力・状況 | 期待結果 |
|---|---|
| `{ "state": "resolved" }` を送り、次に `{ "state": "open" }` を送る | `resolvedAt` が入り、次に null へ戻る |
| `{ "title": "" }` を送る | 400 `bad_body`。何も変わらない |

## feedback.comment.create

| 項目 | 内容 |
|---|---|
| 目的 | 指摘にコメントを足す |
| 口 | `POST …/feedback/{fid}/comments` |
| 認可 | `viewer` のほかの全役割 |
| 副作用 | コメントを一つ足す。書いた人の ID と表示名を写す。指摘の更新の時刻は変えない |
| 使う相手 | 見つからなかった |

要求は `body` (文字列、必須、1〜20000 字) だけ。応答は 201 `{ comment }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `not_found` | 指摘が無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ要求を二度送る | コメントが二つできる |

## asset.list

| 項目 | 内容 |
|---|---|
| 目的 | 素材の記録を名前の順に読む |
| 口 | `GET …/assets` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | 見つからなかった |

`kind` (任意) で絞れる。決めた値でなくても拒否せず、0 件になる。応答は `{ items }`。消していない全件で、上限もページも無い。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 消した素材がある | 出ない |

## asset.create

| 項目 | 内容 |
|---|---|
| 目的 | 素材の記録だけを先に作る。中身の置き場は後で [`asset.finalize`](#assetfinalize) が決める |
| 口 | `POST …/assets` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 記録を一つ足す |
| 使う相手 | 見つからなかった |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `name` | 文字列 | 必須 | 1〜200 字。同じ名前があってもよい |
| `kind` | 文字列 | 必須 | `image`、`sprite`、`model-3d`、`unity-prefab`、`particle`、`other` |
| `mime_type` | 文字列か null | 任意 | 200 字まで |
| `meta` | map | 任意 | 中身は見ない。既定は `{}` |

応答は 201 `{ asset }`。`storageUrl` は `pending://<素材の ID>` で始まる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |

### 素材の状態

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| (無し) | `asset.create` | 記録を足す | 置き場が未定 (`pending://`) | 201 | 二度送ると二つできる |
| 置き場が未定、決定済み | `asset.finalize` | 置き場、大きさ、検査の値を書き換える | 決定済み | `{ asset }` | 可 |
| 消していない物、消した物 | `asset.delete` | 消した時刻を書く。中身と結び付けは残る | 消した | `{ "ok": true }` | 可。時刻は書き直される |
| 消した物 | `asset.finalize` | 置き場などを書き換える | 変更なし (消したまま) | `{ asset }` | 不要 |

消した物を戻す操作は無い。

| 入力・状況 | 期待結果 |
|---|---|
| `kind` に決めた値でない文字列を入れる | 400 `bad_body` |

## asset.presign

| 項目 | 内容 |
|---|---|
| 目的 | 中身を送る先を受け取る |
| 口 | `POST …/assets/{aid}/presign` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | なし |
| 使う相手 | 見つからなかった |

**保存先がまだ無く、返した送り先は必ず 501 を返す** ([`asset.content.upload`](#assetcontentupload))。

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `filename` | 文字列 | 必須 | 1〜255 字 |
| `content_type` | 文字列 | 必須 | 1〜200 字 |

応答は `{ url, method: "PUT", headers: { "content-type" }, storage_url, expires_at }`。`storage_url` は `stub://` で始まる。
`expires_at` は 1 時間後だが、送り先は期限を見ない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `not_found` | 素材が無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 正しい要求 | 200。送り先を返す |

## asset.content.upload

| 項目 | 内容 |
|---|---|
| 目的 | 素材の中身を受け取る口の仮置き。まだ使えない |
| 口 | `PUT …/assets/{aid}/upload-stub` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | なし。本文は受け取って捨てる |
| 使う相手 | [`asset.presign`](#assetpresign) が返す送り先。呼んでいる所は見つからなかった |

いつも 501 `{ message }` を返す。`error` の項目は無い。要求の項目も無い。

| 入力・状況 | 期待結果 |
|---|---|
| 何を送っても | 501。何も保存しない |

## asset.finalize

| 項目 | 内容 |
|---|---|
| 目的 | 中身を置いた場所と、その大きさを記録に書く |
| 口 | `PATCH …/assets/{aid}` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 置き場、大きさ、検査の値を書き換える。中身が在るかは確かめない |
| 使う相手 | 見つからなかった |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `storage_url` | 文字列 | 必須 | 空、null、0、偽でなければ通る。形は見ない |
| `size_bytes` | 整数 | 任意 | 整数でなければ 400 `invalid_value`。**省くと null で上書きする** |
| `checksum_sha256` | 文字列 | 任意 | 形は見ない。**省くと null で上書きする** |

応答は `{ asset }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `storage_url_required` | `storage_url` が無い、本文が JSON でない | 不可 | 要求を直す |
| 404 | `not_found` | 素材が無い | 不可 | 一覧を読み直す |
| 400 | `invalid_value` | `size_bytes` が整数でない | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| `storage_url` だけを送る | 200。前の大きさと検査の値は消える |

## asset.delete

| 項目 | 内容 |
|---|---|
| 目的 | 素材を一覧から外す |
| 口 | `DELETE …/assets/{aid}` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 消した時刻を書く。中身と、物との結び付けは残る |
| 使う相手 | 見つからなかった |

応答は `{ "ok": true }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | 素材が無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 二度消す | 二度とも 200。監査に二件残る |

## asset.link.replace

| 項目 | 内容 |
|---|---|
| 目的 | 物と動かす環境の組に、素材を一つ結び付ける。前の結び付けは置き換える |
| 口 | `PUT …/assets/links` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 結び付けが無ければ足し、あれば書き換える。一つの文で書く |
| 使う相手 | 見つからなかった |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `object_id` | 文字列 | 必須 | 1 字以上。同じ project の物の ID |
| `platform` | 文字列 | 必須 | `web`、`webgl`、`unity`、`2d-web` |
| `asset_id` | 文字列 | 必須 | 1 字以上。同じ project の素材の ID |
| `transform_override` | map か null | 任意 | 中身は見ない |

一つの組だけを書き、ほかの組は変えない。応答は `{ "ok": true }`。結び付けを読む口と、外すだけの口は無い。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `object_not_in_project`、`asset_not_in_project` | 物か素材が無い。前の結び付けは変わらない | 不可 | 正しい ID で送り直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ要求を二度送る | 二度とも 200。結び付けは一つ |
| 無い素材を指す | 400。その組の結び付けは変わらない |
