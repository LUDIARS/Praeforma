---
title: 受け入れの記録・仕様修正タスク・重ね表示・書き出しの API
type: interface
service: praeforma
domain: live-review
status: current
---

# 受け入れの記録・仕様修正タスク・重ね表示・書き出しの API

動かした結果と仕様を照らすための API を定める。受け入れの run、ライブレビューの指摘 (仕様修正タスク)、アプリに重ねて見せる仕様、
画面仕様の書き出しの四つの組からなる。機能の要件と契約の正本は次のとおり。

| 組 | 正本 |
|---|---|
| 受け入れの run | [acceptance-summary.md](../feature/acceptance-summary.md)、[acceptance-script.md](../test/acceptance-script.md)、[表](../data/schema/acceptance.md) |
| 仕様修正タスク | **[live-review.md](../feature/live-review.md)**。値域、上限、状態、エラーはそこにある。ここには口ごとの要点だけを書く |
| 書き出し | [screen-flow.md](../feature/screen-flow.md) |

各節に書いていない項目とエラーは [共通の決まり](api/README.md) に従う。口の `…` は `/api/projects/{pid}` を指す。
受け入れと書き出しの API は、消した印の付いた project でも同じように答える (404 `project_not_found` を返さない)。
仕様修正タスクと重ね表示は、共通の決まりのとおり 404 を返す。

この領域で繰り返し使う形:

- run: `id, projectId, layoutId, platform, trigger, seed, startedAt, finishedAt, status, summary, triggeredBy`
- 結果: `id (整数), runId, acceptanceId, status ("pass"、"fail"、"skip"、"error"), observed, errorMessage, logExcerpt, startedAt, durationMs`
- タスク: [live-review.md](../feature/live-review.md) の登録 1 件。`id, projectId, source, sourceEventId, title, status, layoutId, sceneName, app, annotationCount, assignee, resolutionNote, externalRef, fragmentId, revision, createdBy, createdAt, updatedBy, updatedAt, resolvedAt, layoutApplied`

## 受け入れの run の状態

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| なし | [開始](#acceptancerunstart)。シーンがある | run を一つ足す | `running` | 201 `{ run }` | もう一度呼ぶと、別の run ができる |
| `running` | [event](#acceptanceeventappend) | プロセスのメモリに足す。DB には書かない | 変更なし | 200 | 番号が無いので、出し直すと二重に入る |
| どれでも | [結果の記録](#acceptanceresultrecord)、[評価](#acceptanceeventevaluate) | 同じ条件の結果を消して入れ直す | 変更なし | 200 | 同じ要求は同じ結果になる |
| どれでも | [終了](#acceptancerunfinish) | 状態、時刻、要約を書き、event を捨てる | `passed`、`failed`、`error`、`aborted` (送った値) | 200 `{ run }` | もう一度呼ぶと、状態と時刻が書き換わる |
| `running` | Praeforma の再起動 | 貯めた event が消える | 変更なし | 無し | event を送り直す |

- **終わった run への操作を止めない。** 結果の記録、評価、二度目の終了のどれも通る。
- 終了を呼ばずに送る側が止まると、run は `running` のまま残る。期限で閉じる処理は無い。
- `{rid}` には、`{pid}` の run を渡す。

## acceptance.summary.read

| 項目 | 内容 |
|---|---|
| 目的 | 外の道具が、受け入れの状態を一度に読む |
| 口 | `GET …/acceptance/summary` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | 手元の相手のコードには見つからなかった。[要件](../feature/acceptance-summary.md)では、同じ端末で動く道具 (Breviarium など) |

要求の項目は無い。応答の形と数え方は [PF-ACC-SUM-2](../feature/acceptance-summary.md#pf-acc-sum-2-応答) にある。`latestRun.version` は常に `null`。
run の全件を読んで数える (件数の上限は無い)。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| run が無い | `runs.total` は 0、`latestRun` は `null`、`results` はすべて 0 |
| 最新の run に `error` の結果が一つ | `results.blocked` が 1 |

## acceptance.run.list

| 項目 | 内容 |
|---|---|
| 目的 | run を新しい順に読む |
| 口 | `GET …/acceptance/runs` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | 見つからなかった |

`limit`、`offset` は共通の決まりのとおり。`status` と `layout` (layout の Id) で絞れる。どちらも、決めた値かどうかを確かめず、
当たる物が無ければ空になる。応答は `{ items, limit, offset }`。結果は入らない。

- 小数の `limit` か `offset` は、400 `invalid_limit` か `invalid_offset` になる。

固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| `status=running` | 終わっていない run だけ |
| `status=unknown` | 200。`items` は空 |

## acceptance.run.read

| 項目 | 内容 |
|---|---|
| 目的 | run 一つと、その結果を読む |
| 口 | `GET …/acceptance/runs/{rid}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | 見つからなかった |

応答は `{ run, results }`。`results` は全件で、並びも頁も無い。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | run が無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 開始した直後の run | `results` は空、`finishedAt` は `null` |

## acceptance.run.start

| 項目 | 内容 |
|---|---|
| 目的 | アプリを動かして確かめる一回分を始める |
| 口 | `POST …/acceptance/runs` |
| 認可 | `owner`、`planner`、`designer`、`programmer` |
| 副作用 | run を `running` で足す |
| 使う相手 | 見つからなかった |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `layout_id` | 文字列 | 必須 | 1 字以上。あるシーンの Id |
| `platform` | 文字列 | 必須 | `web`、`unity`、`webgl`、`2d-web` |
| `trigger` | 文字列 | 任意 | `manual` (既定)、`file-save`、`cron`、`ci` |
| `seed` | 文字列か `null` | 任意 | 長さの上限は無い |

知らない項目は捨てる。応答は 201 `{ run }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `layout_not_in_project` | シーンが無い | 不可 | シーンの一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 必須の項目だけを送る | 201。`status` は `running`、`trigger` は `manual` |
| 無い `layout_id` | 400。run は増えない |

## acceptance.result.record

| 項目 | 内容 |
|---|---|
| 目的 | 動かした側で判定した結果を記録する |
| 口 | `POST …/acceptance/runs/{rid}/results` |
| 認可 | `owner`、`planner`、`designer`、`programmer` |
| 副作用 | 送った条件の結果を消してから、まとめて入れる。run の状態は変えない。監査の記録は残さない |
| 使う相手 | 見つからなかった |

`results` は配列で必須。件数の上限は書かれていない (一件に SQL の値を 7 つ使い、合計が 65535 を超えると失敗する)。

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `acceptance_id` | 文字列 | 必須 | 1 字以上。ある受け入れ条件の Id。一つの要求で重ねない |
| `status` | 文字列 | 必須 | `pass`、`fail`、`skip`、`error` |
| `observed` | 何でも | 任意 | 観測した値 |
| `error_message` | 文字列か `null` | 任意 | 長さの上限は無い |
| `log_excerpt` | 文字列か `null` | 任意 | 4096 字まで |
| `duration_ms` | 整数 | 任意 | 0 以上。省くと 0 |

応答は `{ results }` で、その run の結果の全件。

- 消すのと入れるのは、一つのトランザクションで行う。一件でも入らないと、前の結果が全部残る。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `acceptance_id_duplicated` | 同じ条件が二度ある。何も変わらない | 不可 | 重なりを除く |
| 400 | `acceptance_not_in_project` | 条件が無い。何も変わらない | 不可 | 条件の Id を直す |
| 404 | `not_found` | run が無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ条件を `fail` の後に `pass` で送る | 結果は一つで `pass` |
| `results` が空 | 200。何も変わらない |

## acceptance.event.append

| 項目 | 内容 |
|---|---|
| 目的 | アプリで起きた event を、評価のために貯める |
| 口 | `POST …/acceptance/runs/{rid}/events` |
| 認可 | `owner`、`planner`、`designer`、`programmer` |
| 副作用 | プロセスのメモリに足す。DB には書かない |
| 使う相手 | 見つからなかった |

`events` は配列で必須。件数の上限は無い。

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `name` | 文字列 | 必須 | 1〜120 字 |
| `ts` | 整数 | 必須 | 1 以上。1970 年からのミリ秒 |
| `payload` | 名前と値の組 | 任意 | 形だけを見て捨てる |

応答は `{ count, buffered }`。`count` は送った数、`buffered` は貯まっている数。

- run ごとに新しい 5000 件だけを残す。古い物から、知らせずに捨てる。
- 再起動で消える。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `not_found` | run が無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 4999 件ある run に 3 件を足す | `count: 3`、`buffered: 5000` |
| `ts` が 0 | 400。一件も貯まらない |

## acceptance.event.evaluate

| 項目 | 内容 |
|---|---|
| 目的 | 貯めた event を、受け入れ条件の式に当てて合否を記録する |
| 口 | `POST …/acceptance/runs/{rid}/evaluate-events` |
| 認可 | `owner`、`planner`、`designer`、`programmer` |
| 副作用 | [`acceptance.result.record`](#acceptanceresultrecord) と同じ書き方で、結果を書く。event は残る |
| 使う相手 | 見つからなかった |

本文は要らない。式の書き方は [acceptance-script.md](../test/acceptance-script.md) にある。応答は
`{ evaluated, results: { acceptance_id, status, observed, error_message? }[] }`。無効か、式の無い条件は `skip` になり、`error_message` が無い。

- 対象は、`{pid}` の消していない仕様の、`level` が `event` の条件。
- event が一つも無くても評価する。再起動で消えた後に呼ぶと、式は `fail` になり、消えたことは分からない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | run が無い | 不可 | 一覧を読み直す |
| 500 | `internal_error` | 式が JSON の数や文字列や `null` | 不可 | 式を直す |

| 入力・状況 | 期待結果 |
|---|---|
| 順に起きた 2 つの event と、その並びの `sequence` | `pass`。`observed.span_ms` に間の時間 |
| 式が JSON として読めない | その条件だけが `error`。`error_message` は `bad_expression: ` で始まる |

## acceptance.run.finish

| 項目 | 内容 |
|---|---|
| 目的 | run を終える |
| 口 | `POST …/acceptance/runs/{rid}/finish` |
| 認可 | `owner`、`planner`、`designer`、`programmer` |
| 副作用 | 状態、`finishedAt`、`summary` を書き、貯めた event を捨てる |
| 使う相手 | 見つからなかった |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `status` | 文字列 | 必須 | `passed`、`failed`、`error`、`aborted` |
| `summary` | 名前と数の組 | 任意 | 省くと `{}` |

応答は `{ run }`。結果から状態を決めることはせず、送られた値をそのまま書く。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `not_found` | run が無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| `running` の run を `passed` で終える | 200。`finishedAt` に時刻 |
| 終わった run をもう一度 `failed` で終える | 200。`failed` に書き換わる |

## revision.task.create

| 項目 | 内容 |
|---|---|
| 目的 | 動いているアプリに付けた指摘を、一回の提出ごとに一つのタスクとして登録する |
| 口 | `POST …/revision-tasks` |
| 認可 | `viewer` 以外 |
| 副作用 | タスク、画像、断片を一つのトランザクションで足す。監査の記録と変更の知らせは無い |
| 使う相手 | `browser-live-review` (待ちは 10 秒) |
| 要求の大きさ | 8 MiB。超えると 413 `payload_too_large` |

要求は [`pf-live-review/1`](../feature/live-review.md#1-データ契約-pf-live-review1)。知らない項目は拒否する。応答は、作れば 201
`{ task, replayed: false, warnings }`、同じ `clientSubmissionId` を同じ本文で送れば 200 `{ task, replayed: true }`。
`warnings` は `unknown_layout`、`images_dropped_storage_full`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_live_review` | 契約に合わない。`detail` は共通の形か、`{ code, shotId? }` (`invalid_json`、`image_too_large`、`image_signature_mismatch`、`images_too_large`) | 不可 | 提出を直す |
| 409 | `revision_task_event_conflict` | 同じ `clientSubmissionId` で、本文か作った人が違う | 不可 | 新しい番号で出す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じバイト列を二度送る | 二度目は 200 `replayed: true`。タスクと断片は一つ |
| 空白だけが違う本文を、同じ番号で送る | 409。前のタスクは変わらない |

## revision.task.list

| 項目 | 内容 |
|---|---|
| 目的 | タスクを新しい順に読む |
| 口 | `GET …/revision-tasks` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser`、`Ac` (`status` を付けて 50 件ずつ) |

`limit`、`offset` は共通の決まりのとおりで、整数に限る。`status` は `open`、`in_progress`、`resolved`、`rejected`。`layout_id` でも絞れる。
応答は `{ items, hasMore, counts, canEdit, limit, offset }`。`counts` は、絞り込みに関係なく、project 全体の状態ごとの件数。
画像と提出の中身は入らない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_page` | `limit` か `offset` が整数でない | 不可 | 要求を直す |
| 400 | `invalid_status` | 決めた値でない | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| `status=open` で 51 件ある | 50 件と `hasMore: true`、`counts.open` は 51 |

## revision.task.read

| 項目 | 内容 |
|---|---|
| 目的 | タスク一つと、提出の中身、画像の一覧を読む |
| 口 | `GET …/revision-tasks/{tid}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser`、`Ac` (登録の直前にも読み直す) |

応答は `{ task, payload: { shots, annotations }, images: { shotId, contentType, byteLength, deletedAt, url }[], canEdit, canApplyLayout, layoutLinks }`。

- `payload` の画像は種類だけで、中身は [`revision.task.image.read`](#revisiontaskimageread) で読む。消した画像の `url` は `null`。
- `layoutLinks` は配置の指摘の Id ごとに、結び付いた部品 `{ linked: true, layoutId, frameId, elementId, sceneRevision }` か、理由 `{ linked: false, reason }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `revision_task_not_found` | タスクが無い、別の project のタスク | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 反映済みの配置の指摘 | `linked: false`、`reason: "revision_layout_already_applied"` |

## revision.task.image.read

| 項目 | 内容 |
|---|---|
| 目的 | ショットの画像を読む |
| 口 | `GET …/revision-tasks/{tid}/images/{shotId}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser`、`Ac` (同じ 1 MiB の上限で受ける) |

応答は画像そのもので、`content-type` は `image/jpeg`、`image/png`、`image/webp` のどれか。1 枚 1 MiB まで。
`x-content-type-options: nosniff` と `content-security-policy: default-src 'none'; sandbox` を付ける。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `revision_task_image_not_found` | 画像が無い、消した、別の project のタスク | 不可 | タスクを読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 画像を消した後に読む | 404 |

## revision.task.update

| 項目 | 内容 |
|---|---|
| 目的 | 状態、担当、対応の覚え書き、外の参照を変える |
| 口 | `PATCH …/revision-tasks/{tid}` |
| 認可 | `viewer` 以外 |
| 副作用 | タスクを書き、`revision` を 1 上げる。監査の記録は残さない |
| 使う相手 | `browser`、`Ac` (登録したときに `in_progress` と `externalRef` を書く) |
| 要求の大きさ | 32 KiB |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `expectedRevision` | 整数 | 必須 | 1 以上 |
| `status` | 文字列 | 任意 | `open`、`in_progress`、`resolved`、`rejected`。進める順は [PF-LR-3](../feature/live-review.md#2-api-apiprojectspidrevision-tasks) |
| `assignee` | 文字列か `null` | 任意 | 128 字まで。空白だけなら `null` |
| `resolutionNote` | 文字列 | 任意 | 4000 字まで |
| `externalRef` | 文字列か `null` | 任意 | 256 字まで。空白だけなら `null` |

知らない項目は拒否する。応答は `{ task }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_revision_task_patch` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `revision_task_not_found` | タスクが無い | 不可 | 一覧を読み直す |
| 409 | `revision_task_revision_conflict` | 番号が違う (ほかの処理が先に取った) | 不可 | 読み直して出し直す |
| 409 | `revision_task_invalid_transition` | 許さない遷移。`detail` に `from` と `to` | 不可 | 状態を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| `open` を `in_progress` にする | 200。`revision` が 1 上がる |
| 同じ番号で二人が取る | 一人は 200、もう一人は 409 |
| `open` を直接 `resolved` にする | 409 `revision_task_invalid_transition` |

## revision.task.image.delete

| 項目 | 内容 |
|---|---|
| 目的 | 残したくない画像だけを消す |
| 口 | `DELETE …/revision-tasks/{tid}/images/{shotId}` |
| 認可 | `viewer` 以外 |
| 副作用 | 画像の中身を空にし、消した時刻を書く。タスクと指摘は残り、`revision` も変わらない。監査の記録は残さない |
| 使う相手 | `browser` |

応答は `{ deleted: true, alreadyDeleted }`。二度目は `alreadyDeleted: true` で成功する。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `revision_task_image_not_found` | 画像が無い、別の project のタスク | 不可 | タスクを読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 二度消す | どちらも 200。二度目は `alreadyDeleted: true` |

## revision.task.layout.apply

| 項目 | 内容 |
|---|---|
| 目的 | 人が、配置の指摘をシーンの部品の位置に反映する |
| 口 | `POST …/revision-tasks/{tid}/annotations/{aid}/apply-to-scene` |
| 認可 | `owner`、`planner` |
| 副作用 | シーンの文書、反映の記録、タスクの `revision` を一つのトランザクションで書く。シーンの変更の知らせを送る |
| 使う相手 | `browser` |
| 要求の大きさ | 4 KiB |

要求は `expectedRevision` (タスク。1 以上の整数) と `expectedSceneRevision` (0 以上の整数) で、どちらも必須。応答は
`{ task, document, layoutId, elementId }`。結び付きの条件と位置の計算は [live-review.md §6](../feature/live-review.md#6-シーンに反映設計-175) にある。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_layout_apply` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `revision_annotation_not_layout`、`invalid_scene` | 配置の指摘でない、動かした後の文書が検査に通らない | 不可 | 指摘かシーンを直す |
| 404 | `revision_task_not_found`、`revision_annotation_not_found` | 対象が無い | 不可 | 読み直す |
| 409 | `revision_task_revision_conflict`、`scene_revision_conflict` | 番号が違う | 不可 | 読み直して出し直す |
| 409 | `revision_layout_not_linked`、`revision_layout_aspect_mismatch`、`revision_layout_already_applied` | 結び付かない、縦横比が違う、反映済み | 不可 | シーンの画面で直す |

シーンの層の参照が正しくないときは、[シーンの保存](scenes.md#scenedocumentsave)と同じエラーになる。どのエラーでも、シーンもタスクも変わらない。

| 入力・状況 | 期待結果 |
|---|---|
| 結び付いた指摘を反映する | シーンとタスクの番号が 1 ずつ上がる。タスクの状態は変わらない |
| 同じ指摘を二度反映する | 二度目は 409 `revision_layout_already_applied` |

## review.overlay.read

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 動いているアプリに、シーンの仕様、シナリオ、実装の状況を重ねて見せる |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project のメンバーの利用者の証明 (全役割) |
| 副作用 | なし |
| 使う相手 | `browser-overlay`、Unity の拡張 |
| `waitMs` | 1000 |
| `timeoutMs` | 35000。`material` の遅い方の子 25 秒、`tela` の 5 秒、終わりの記録の 5 秒の和 |
| `retainMs` | 300000。いつでも読み直せるので、既定の 1 時間より短くする |
| `durable` | `false`。副作用が無いので、再起動の後は新しい `chain` でやり直せる |
| `cancel` | `cooperative`。Actio への呼び出しに取消を伝える |
| 同時に進める数 | project ごとに 2。サービス全体で 8 (今は上限が無い)。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みで、消していない project |
| `scene` | Id | 任意 | その project のシーン。省くと、シーンで絞らない |
| `format` | 文字列 | 任意 | `data` (既定) か `tela` |
| `frame` | 文字列 | 任意 | `format` が `tela` のときの、シーンの画面の番号。省くと最初の画面 |

### チェーンの形

```text
review-overlay
├─ material                            見せる物を揃える
│  ├─ overlay                          仕様、シナリオ、シーン、受け入れの要約を返す
│  └─ implementation                   Actio の実装の状況 (呼び出し。下は Actio が足す)
└─ tela           after material       Tela の文書を返す (format が tela のときだけ)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `material` | - | 必須 | なし (二つの子を待つ区切り) | なし | 自分 | 子の遅い方。上限 25 秒 |
| `overlay` | - | 必須 | 下の表 | `overlay-too-large` (再試行不可。一つのフレームに収まらない) | 自分 | DB の読み取り。計っていない。上限 10 秒 |
| `implementation` | - | 任意 | `items: { kind, id, title, specificationRevision, state, tasks, confirmation }[]` | `actio-unreachable` (再試行可)、`actio-failed` (再試行可。形が違うときも)、`refused` | `Ac` の、チームの実装の状況を読む操作 | 計っていない。上限 25 秒 (Actio の今の口の期限 20 秒より長く取る) |
| `tela` | `material` | 必須 | `document:文字列, sceneName:文字列` | `tela-scene-limit` (再試行不可。32 を超える)、`tela-element-limit` (再試行不可。1024 を超える) | 自分 | 計っていない。上限 5 秒 |

`overlay` の `result`:

| 項目 | 型 | 内容 |
|---|---|---|
| `teamId` / `projectName` | 文字列 | `teamId` は project の `orgId` |
| `scene` | `{ id, name, canvas }` か `null` | 指定したシーンの画面 |
| `specs` | `{ id, code, title, description, status, version }[]` | シーンを指したら、そのシーンに置いた仕様と、対象が一つも無い仕様。指さなければ全件 |
| `scenarios` | `{ id, name, category, experience, visualDirection, goal, successOutcome, revision, canvas, evidence[] }[]` | そのシーンに繋がるシナリオ |
| `acceptance` | [受け入れの要約](#acceptancesummaryread)と同じ | project 全体 |
| `actio` | `requested`、`unconfigured`、`too-deep` のどれか | `requested` のときだけ `implementation` を足す |

- 深さは自分の分で 3。必ず作る単位は `tela` を含めて 4 つ。渡された `call` の深さが 6 を超えるか、`unitLimit` が 4 より小さければ
  `CHAIN_LIMIT_EXCEEDED` で拒否する。Actio には `unitLimit` を 8 (`implementation` 自身を含む) で渡す。
- `implementation` の失敗は、根を失敗にしない。`tela` は、状況が分からないと書いた文書を作る。
- `overlay` が先に届いたら、呼び出し元は仕様を先に見せてよい。`implementation` の `items` は、`overlay` の `specs` と `scenarios` にある
  `id` の物だけを使う。
- `overlay` の件数には、今は上限が無い。フレームの上限が決まったら、頁に分ける形を決める。
- Actio を待つ間は、DB の接続を持たない。**Actio は答えるために [`review.manifest.read`](#reviewmanifestread) を呼び返すので、待つ間に作業スレッドも塞がない。**

### 応答とエラー

| 項目 | 型 | 内容 |
|---|---|---|
| `specs` / `scenarios` | 整数 | 返した件数 |
| `implementation` | 文字列 | `available`、`unconfigured`、`too-deep`、`failed` のどれか |

`data` は `succeeded` のときだけ入れる。要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) と、チェーンの仕様の code を使う。
シーンか `frame` が無ければ `PF_NOT_FOUND`。根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| Actio の接続が設定されていない | 1 秒以内に `succeeded`。`implementation` の単位は無く、`data.implementation` は `unconfigured` |
| Actio が 3 秒で答える | 1 秒で `pending`。`overlay` の結果が入っている。後から `implementation` が push で届き、根が `succeeded` になる |
| Actio が止まっている | `implementation` は `actio-unreachable` で `failed`、根は `succeeded` |
| `format=tela` で要素が 1025 件になる | `tela` は `tela-element-limit` で `failed`、根は `failed`。`overlay` の結果は残る |
| 同じ `chain` と `call` で出し直す | Actio を二度呼ばず、今の封筒を返す |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `GET …/review-overlay`。`layout_id`、`format=tela`、`frame_id` を付けられる。応答は `{ projectId, teamId, projectName, scene, scenarios, implementation { state ("available" か "unavailable"), message, items }, specs, acceptance }`。`format=tela` なら `{ telaDocument, sceneName }`。Actio の答えを 15 秒まで待ってから、まとめて返す |
| 今のエラー | 404 `project_not_found`、`scene_not_found`。400 は `error` に日本語の文が入る (`指定したシーン画面がありません。`、`Tela へ書き出せるシーンは32件までです。`、`Tela へ書き出せる要素は1024件までです（現在N件）。`)。Actio の失敗はエラーにせず、`implementation.state` を `unavailable` にする |
| 今の相手 | `libraries/browser-overlay/index.mjs` (期限は付けない)、`Packages/jp.ludiars.praeforma/Editor/Api/EditorWorkspaceApi.cs` (`format=tela`。待ちは 15 秒) |
| 変わること | Actio を待たずに仕様が見える。Actio が分からないことは、単位の失敗として届く。400 の文は `error.kind` になる |
| 並べて動かす間 | ブラウザの部品と Unity の拡張は、アプリに組み込まれて配られている。両方が新しい口に替わり、呼び出しが無くなったことを確かめ、人が許すまで今の口を残す |

## review.manifest.read

| 項目 | 内容 |
|---|---|
| 目的 | Actio が、実装の状況を結び付ける仕様とシナリオの一覧と、その内容の版を読む |
| 口 | `GET …/review-overlay/manifest` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `Ac` (`cpp/areas/plansupport/praeforma/client.cpp`。待ちは 10 秒、応答は 16 MiB まで) |

要求の項目は無い。応答は `{ projectId, teamId, subjects: { kind ("spec" か "scenario"), id, title, revision, description }[] }`。
すべて文字列で、`null` は無い。頁は無く、全件を返す。

- `teamId` は project の `orgId`。Actio は、これが自分のチームの番号と同じでなければ 403 で拒否する。
- `revision` は、内容から計算した SHA-256。仕様なら、仕様、対象、受け入れ条件、置いたシーンの文書 (対象が一つも無ければ全部のシーン) を含む。**シナリオは、project の仕様の全部を含むので、
  どの仕様を変えてもすべてのシナリオの `revision` が変わる。** Actio では、結び付けたタスクが「仕様が変わった」に戻る。
- 廃止 (`obsolete`) の仕様は入らない。
- DB の読み取りと計算だけなので `単発` とする。シナリオの数と仕様の量を掛けた計算になる。計っていない。1 秒に収まらなければ、
  `revision` を保存しておく形に変える。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | project が消されている (共通の `project_not_found` ではない) | 不可 | 一覧を読み直す |
| 404 | `ux_canvas_not_found` | 画面の図の無いシナリオが一つでもある | 不可 | そのシナリオの図を作る |

| 入力・状況 | 期待結果 |
|---|---|
| 何も変えずに二度読む | `revision` はすべて同じ |
| 仕様の受け入れ条件を一つ変える | その仕様と、すべてのシナリオの `revision` が変わる |

## export.model.read

| 項目 | 内容 |
|---|---|
| 目的 | 画面、遷移、画面とドメインに置いた仕様を、一つの JSON で読む |
| 口 | `GET …/export/model.json` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser`、`Cc` (`src/developer-tools/research.ts`。応答は 8 MiB まで、待ちは 30 秒。中の形は確かめない) |

要求の項目は無い。応答は
`{ projectName, anatomiaRepo, screens, transitions, domains, ccLinks }`。

| 項目 | 型 |
|---|---|
| `screens` | `{ id, name, description, kind, domainName, anatomiaDomain, widgets: { placementId, objectId, name, widget, label, action, domainName }[], requirements }[]` |
| `transitions` | `{ id, fromLayoutId, toLayoutId, sourcePlacementId, trigger, condition, label, ordinal }[]` |
| `domains` | `{ id, name, description, anatomiaDomain, requirements }[]` |
| `ccLinks` | `{ targetKind, targetId, ccKind, ccId, status }[]` |
| `requirements` | `{ code, title, description, priority, category, acceptance:文字列[] }[]`。受け入れ条件は、有効な物だけ |

- **仕様の全部ではない。** 対象に画面か domain を持つ仕様だけが入る。対象が無い仕様、物、遷移、project だけを対象にする仕様は入らず、
  抜けたことも示さない。全部を読むなら仕様の一覧 `GET …/specs` を使う。
- 仕様の `id` と状態は無い。廃止と下書きの仕様も、区別なく入る。
- 一つの仕様は、対象の数だけ繰り返す。件数と大きさの上限は無い。

固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 一つの仕様を 2 つの画面に置いた | 両方の `requirements` に同じ中身が入る |
| 対象の無い仕様 | どこにも入らない |

## export.flow.read

| 項目 | 内容 |
|---|---|
| 目的 | 画面の遷移の図を、Mermaid の文字列で読む |
| 口 | `GET …/export/flow.mmd` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

| 項目 | 値 | 既定 |
|---|---|---|
| `group` | `domain` なら、Anatomia のドメインごとに囲む | 囲まない |
| `direction` | `TB` なら上から下 | 左から右 |
| `download` | `1` なら `content-disposition: attachment; filename="flow.mmd"` を付ける | 付けない |

違う値は、エラーにせず既定にする。応答は `text/vnd.mermaid; charset=utf-8`。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 画面が無い | `flowchart LR` の一行だけ |
| 画面の名前に `"` がある | `'` に替わる |

## export.document.read

| 項目 | 内容 |
|---|---|
| 目的 | 画面仕様書を Markdown で読む |
| 口 | `GET …/export/spec.md` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

`download=1` なら `content-disposition: attachment; filename="spec.md"` を付ける。応答は `text/markdown; charset=utf-8`。章の並びは
[screen-flow.md §7.2](../feature/screen-flow.md#72-仕様書-specmd) にある。元は [`export.model.read`](#exportmodelread) と同じなので、
入らない仕様も同じ。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| Concordia との接続が無い | 5 章が無い |
| 要件の無い画面 | `(要件なし)` と書く |
