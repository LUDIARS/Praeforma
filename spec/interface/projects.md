---
title: 稼働の確認・利用者・プロジェクトの API
type: interface
service: praeforma
domain: project-access
status: current
---

# 稼働の確認・利用者・プロジェクトの API

稼働の確認、自分が誰かの確認、プロジェクトとメンバー、最近の出来事の API を定める。機能の要件は
[project-registration.md](../feature/project-registration.md)、[project-dashboard.md](../feature/project-dashboard.md)、
[local-mode.md](../feature/local-mode.md) にある。

各節に書いていない項目とエラーは [共通の決まり](api/README.md) に従う。口の `…` は `/api/projects/{pid}` を指す。
実装は `native/src/pf/http/app.cpp`、`routes/read_core.cpp`、`areas/a01_auth_projects/projects.cpp`、
`areas/a08_management/project_events.cpp`。

**この領域の `{pid}` の API は、消した印の付いた project でも同じように答える。** 共通の 404 `project_not_found` は返さない。
消えているかどうかは、`project.deletedAt` で見る。

この領域で繰り返し使う形:

- project: `id, name, description, uxExperience, uxDesign, uxGoal, uxStory, uxEmotions, uxCatchcopy, uxCatchcopyOrigin, uxTarget, uxGoalRevision, orgId, ownerUserId, platforms (文字列の配列), defaultLayoutId, anatomiaRepo, repoDataDir, createdAt, updatedAt, deletedAt`
- メンバー: `id, projectId, userId, role, displayName, joinedAt, lastSeenAt`

## service.health.read

| 項目 | 内容 |
|---|---|
| 目的 | サービスが動いているかと、個人用モードかどうかを読む |
| 口 | `GET /api/health` |
| 認可 | 無し。認証もしない。個人用モードの `Origin` の確認は受ける |
| 副作用 | なし |
| 使う相手 | `browser` (起動の時に `localMode` を見る)、`browser-live-review` (届くかどうか)、Excubitor (`excubitor.catalog.yaml`。30 秒ごと、待ちは 1 秒) |

要求の項目は無い。応答は
`{ ok: true, service: "praeforma", version, port, db ("connected" か "down"), storage: "postgres", localMode }`。

- `db` は、裏で 5 秒ごとに確かめた最後の結果 (1 回は 2 秒で諦める)。要求のたびには確かめないので、DB が遅くても応答は遅れない。
- `ok` は常に `true`、状態は常に 200。この口が答えるのは「このサービスが応答できるか」だけで、DB が使えないことは番号に出ない (AIFormat `RULE_SRE.md` 2.2)。
- DB に繋がらずに起動したときは、DB が戻っても `down` のまま。ほかの口も、再起動するまで 500 `db_unavailable` で断る。
- 認証の無い口なので、DB に繋がらない理由は返さない。理由は起動の時のログにある。

固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| DB に繋がらずに起動した | 200 `ok: true`、`db: "down"` |
| 動いている間に DB が止まる | およそ 7 秒までに `db: "down"`。戻れば `connected` に変わる |
| 個人用モードで、許可していない `Origin` から読む | 403 `local_origin_rejected` |

## auth.identity.read

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、今の証明が誰のものかを確かめる |
| 口 | `GET /api/auth/me` |
| 認可 | 認証だけ。project の役割は見ない |
| 副作用 | なし |
| 使う相手 | `browser` |

要求の項目は無い。応答は `{ userId, displayName, role, projectKey }`。`displayName` と `projectKey` は `null` がある。

- `role` は Cernere での役割で、証明に無ければ `general`。**project の役割ではない。** project の役割は [`project.member.list`](#projectmemberlist) で読む。
- 個人用モードでは `local-reviewer`、`Local Reviewer`、`owner`、`null` を返す。
- DB を使わないので、DB が使えなくても答える。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 複数人モードで証明が無い | 401 `unauthorized` |
| `displayName` の無い証明 | 200 で `displayName: null` |

## project.list

| 項目 | 内容 |
|---|---|
| 目的 | 自分がメンバーの project を、最近 git が動いた順に読む |
| 口 | `GET /api/projects` |
| 認可 | 認証だけ。メンバーである project だけを返す |
| 副作用 | なし |
| 使う相手 | `browser`、Unity の拡張 (`total` まで読む)、`Ac` (50 件ずつ)、`Cc` (100 件ずつ。仕様の調べ物、文脈のリンク、指示の断片) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `limit`、`offset` | 数 | 任意 | 共通の「ページ」のとおり |
| `q` | 文字列 | 任意 | 空白で区切った語のすべてを、名前、説明、`orgId` のどこかに含む物。全角と半角、大文字と小文字は区別しない |
| `team` | 文字列 | 任意 | `orgId` と同じ物 |

応答は `{ items, total, teams, limit, offset }`。`items` は project に `gitUpdatedAt` (時刻か `null`) を足した形。`total` は絞り込んだ後、
頁に分ける前の件数。`teams` は、絞り込む前の全件の `orgId` を重ならないように並べたもの。消した project は入らない。

並びは、`gitUpdatedAt` の新しい順、次に `updatedAt` の新しい順、次に `id` の大きい順。

**単発とした理由。** git は起動しない。個人用モードのときだけ、リポジトリの置き場所の直下を見て、名前か `anatomiaRepo` が
同じフォルダの `logs/HEAD` の末尾 64 KiB を読む。結果は 60 秒覚え、同時に来た要求は一度の読み取りを待つ。
計っていない。読み取りに時間の上限は無い。複数人モードでは読まず、`gitUpdatedAt` はすべて `null`。

- 並びは要求の間に変わることがある。頁をまたいで読むと、同じ物が二度出たり、抜けたりする。

固有のエラーは無い (`invalid_limit`、`invalid_offset` は共通)。

| 入力・状況 | 期待結果 |
|---|---|
| 一つもメンバーでない | `items` と `teams` は空、`total` は 0 |
| `q` に当たる物が 3 件、`limit=2` | 2 件と `total: 3` |

## project.create

| 項目 | 内容 |
|---|---|
| 目的 | project を作り、作った人を `owner` にする |
| 口 | `POST /api/projects` |
| 認可 | 認証だけ。誰でも作れる |
| 副作用 | project とメンバーを一つずつ、一つのトランザクションで足す |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `name` | 文字列 | 必須 | 1〜200 字 |
| `description` | 文字列か `null` | 任意 | 2000 字まで |
| `org_id` | 文字列 | 必須 | 1 字以上。Actio のチームの番号として使う。あることは確かめない |
| `platforms` | 文字列の配列 | 任意 | 省くと `["web"]`。値と件数の決まりは無い |

知らない項目は捨てる。応答は 201 `{ project }`。同じ要求を二度送ると、二つできる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| `name` と `org_id` だけを送る | 201。`platforms` は `["web"]`、自分が `owner` |
| `name` が空 | 400 `bad_body`。何も増えない |

## project.read

| 項目 | 内容 |
|---|---|
| 目的 | project を一つ読む |
| 口 | `GET …` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser`、`Cc` (文脈のリンクを出す前に、読めるかどうかを確かめる) |

要求の項目は無い。応答は `{ project }`。`gitUpdatedAt` は入らない。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| メンバーでない project | 403 `role_required` |
| 消した project | 200。`deletedAt` に時刻が入っている |

## project.update

| 項目 | 内容 |
|---|---|
| 目的 | project の名前、説明、Anatomia の repo などを変える |
| 口 | `PATCH …` |
| 認可 | `owner` |
| 副作用 | 送った項目と `updatedAt` を書く |
| 使う相手 | `browser` (`anatomia_repo` だけ) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `name` | 文字列 | 任意 | 1〜200 字 |
| `description` | 文字列か `null` | 任意 | 2000 字まで |
| `platforms` | 文字列の配列 | 任意 | 値と件数の決まりは無い |
| `default_layout_id` | 文字列か `null` | 任意 | あることは確かめない |
| `anatomia_repo` | 文字列か `null` | 任意 | `名前` か `所有者/名前`。各部分は英数字で始まり、英数字、`.`、`_`、`-` だけ |

知らない項目は捨てる。`{}` でも `updatedAt` は新しくなる。応答は `{ project }`。番号の照合は無く、後から書いた方が残る。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| `{ "anatomia_repo": null }` | repo の設定が消える。ほかの項目は変わらない |
| `planner` が送る | 403 `role_required` |

## project.delete

| 項目 | 内容 |
|---|---|
| 目的 | project を一覧から消す |
| 口 | `DELETE …` |
| 認可 | `owner` |
| 副作用 | `deletedAt` と `updatedAt` を書く。中身は消さない |
| 使う相手 | 見つからなかった |

本文は要らない。応答は `{ ok: true }`。もう一度呼ぶと、`deletedAt` が新しくなる。**消した印を外す API は無い。** 固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 消した後に一覧を読む | 出てこない |
| 消した後に [`project.read`](#projectread) で読む | 200 |

## project.member.list

| 項目 | 内容 |
|---|---|
| 目的 | メンバーと役割を読む |
| 口 | `GET …/members` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

要求の項目は無い。応答は `{ items }` で、メンバーの全件を返す。並び、件数の上限、頁は無い。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| `viewer` が読む | 200。自分を含む全員 |

## project.member.create

| 項目 | 内容 |
|---|---|
| 目的 | 利用者をメンバーに足す |
| 口 | `POST …/members` |
| 認可 | `owner` |
| 副作用 | メンバーを一つ足す |
| 使う相手 | 見つからなかった |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `user_id` | 文字列 | 必須 | 1 字以上。Cernere の利用者の番号。いることは確かめない |
| `role` | 文字列 | 必須 | `owner`、`planner`、`designer`、`programmer`、`reviewer`、`viewer` |
| `display_name` | 文字列か `null` | 任意 | 200 字まで |

応答は 201 `{ member }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 409 | `member_already_exists` | 既にメンバー | 不可 | 役割を変えるなら [`project.member.update`](#projectmemberupdate) |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ利用者を二度足す | 二度目は 409 |
| 同じ利用者を同時に二度足す | 一方は 201、もう一方は 409。メンバーは一つ |

## project.member.update

| 項目 | 内容 |
|---|---|
| 目的 | メンバーの役割を変える |
| 口 | `PATCH …/members/{mid}` |
| 認可 | `owner` |
| 副作用 | 役割を書く |
| 使う相手 | 見つからなかった |

要求は `role` だけで、必須。値は [`project.member.create`](#projectmembercreate) と同じ。応答は `{ member }`。

- **最後の `owner` も降りられる。** その後は、誰も project とメンバーを変えられない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `not_found` | メンバーが無い、別の project のメンバー | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 別の project のメンバーの番号 | 404。何も変わらない |

## project.member.delete

| 項目 | 内容 |
|---|---|
| 目的 | メンバーを外す |
| 口 | `DELETE …/members/{mid}` |
| 認可 | `owner` |
| 副作用 | メンバーの行を消す |
| 使う相手 | 見つからなかった |

本文は要らない。応答は `{ ok: true }`。最後の `owner` も外せる ([`project.member.update`](#projectmemberupdate) と同じ)。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | メンバーが無い、別の project のメンバー | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ人を二度外す | 二度目は 404 |

## project.event.list

| 項目 | 内容 |
|---|---|
| 目的 | ダッシュボードに出す最近の出来事を、新しい順に読む |
| 口 | `GET …/events` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

`limit` は 1 以上の整数で、既定 30、上限 100 (超えた分は 100 に丸める)。`offset` は無い。応答は
`{ items: { id, kind, at, title, detail, actor, target }[], limit }`。

- `kind` は `fragment`、`systematize`、`scene`、`transition`、`spec`、`actor` のどれか。出す操作の決まりは
  [project-dashboard.md](../feature/project-dashboard.md) の PF-DASH-3 と PF-DASH-4 にある。
- `target` は `{ kind, id }` か `null`。`kind` は `fragment`、`spec`、`layout`、`transition`、`object` のどれか。`detail` と `actor` も `null` がある。
- 出来事は保存していない。断片、版の履歴、`audit_log` から、それぞれ `limit` 件を読んで合わせる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_limit` | `limit` が 1 以上の整数でない | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| `limit=500` | 100 件まで。応答の `limit` は 100 |
| `limit=0` | 400 `invalid_limit` |
