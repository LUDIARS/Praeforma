---
title: 共同編集の WebSocket
type: interface
service: praeforma
domain: collaborative-editing
status: current
---

# 共同編集の WebSocket

同じ project を開いている人どうしで、いる人、カーソル、編集の操作を配る。表の形は
[collab.md](../data/schema/collab.md)、移したときの記録は [02-collab.md](../plan/native-migration/02-collab.md) にある。

共通の値は [共通の決まり](api/README.md) に従う。実装は `native/src/pf/areas/a02_collab/`。

## collab.edit

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 同じ project を編集している人に、互いの操作とカーソルをすぐ見せる |
| 口 | WebSocket `/ws/edit?project={pid}` |
| 認証 | つないだ後の最初の `auth` で証明を送る。`Authorization` は読まない |
| 認可 | project のメンバー。`op` を送れるのは `owner`、`planner`、`designer` |
| 副作用 | あり。`edit_sessions` に接続を、`edit_ops` に操作を足す。物やシーンは変えない |
| 使う相手 | 見つからなかった (画面、Unity の拡張、ライブラリのどれも使っていない) |
| 答え方 | 種別ごとに `単発`。`op` には、送った人への答えが無い |
| 同時に進める数 | 接続は HTTP と合わせて 1024。一つの接続の中では、届いた順に一つずつ処理する |

**個人用モードでは受けない。** ただの HTTP の要求として扱うので、つながらない。

操作を配るだけで、仕様の版は確かめない。版の食い違いは、書き込みの HTTP の API が見つける。HTTP で書いた変更は、ここには流れない。

### つなぐとき

| 状態 | 条件 | 復旧 |
|---|---|---|
| 101 | つながった。まだ誰でもない | `auth` を送る |
| 400 | 切り替えの要求の形が違う (`Sec-WebSocket-Version` が 13 でないなど) | 要求を直す |
| 403 | `project` が無いか空 | `project` を付ける |
| 404 | `/ws/edit` と違う path (`/ws/edit/` も違う) | path を直す |

サブプロトコルは返さない。

### 相手から Praeforma へ

一通が一つの JSON で、`type` で種別を示す。知らない項目は無視する。知らない `type` にも答えない。

| `type` | 項目 | 答え |
|---|---|---|
| `auth` | `token` (文字列、必須。Cernere が出した証明) | 成功なら `hello`、続けて全員に `presence`。失敗なら `error` の後に閉じる |
| `cursor` | `payload` (何でも。省くと `null`) | 自分も含む全員に `presence` |
| `op` | `op`、`target_kind`、`target_id` (文字列、必須。空は不可)、`payload` (何でも。省くと `{}`)、`prev_version` (数、任意) | **送った人には何も返さない。** ほかの参加者に `op` |
| `pong` | 無し (`ts` は読まない) | 無し |

- `op` の三つの文字列に、決まった値は無い。長さの上限も無い。型の違う値は、無いものとして扱う。
- `prev_version` は記録して配るだけで、比べない。
- `auth` が通った後に、もう一度 `auth` を送っても何も起きない。

### Praeforma から相手へ

| `type` | 項目 | 送るとき |
|---|---|---|
| `hello` | `session_id` | `auth` が通った |
| `presence` | `users: { user_id, display_name (null 可), session_id, cursor (null 可) }[]` | 誰かが入った、出た、`cursor` を送った。入った順の全員 |
| `op` | `id` (整数か `null`)、`op`、`target_kind`、`target_id`、`payload`、`prev_version` (`null` 可)、`user_id`、`session_id`、`created_at` (`null` 可) | ほかの参加者が `op` を送った |
| `ping` | `ts` (1970 年からのミリ秒) | 参加してから 30 秒ごと |
| `error` | `code`、`message` | 下の表 |

- `id` と `created_at` が `null` の `op` は、DB に書けなかったことを示す。配るのは続ける。
- `id` は全 project を通した番号で、順に増えるが、続き番号ではない。
- **切れていた間の `op` を取り直す方法は無い。** つなぎ直したら、HTTP の API で今の内容を読み直す。

### エラーと閉じる番号

| `error` の `code` | 条件 | 接続 |
|---|---|---|
| `bad_json` | JSON として読めない、入れ子が 1000 段を超える | 保つ |
| `bad_op` | `op`、`target_kind`、`target_id` のどれかが無いか空 | 保つ |
| `auth_required` | 最初の一通が `auth` でない、`token` が無い | 4001 で閉じる |
| `invalid_token` | 証明を検証できない | 4002 で閉じる |
| `forbidden` | project のメンバーでない、project が無い | 4003 で閉じる |
| `forbidden` | `owner`、`planner`、`designer` でない人が `op` を送った | 保つ |
| `db_unavailable` | DB に繋がらず、役割を引けない | 4013 で閉じる |

| 番号 | 条件 | 相手がすること |
|---|---|---|
| 4001 `auth_required`、4002 `invalid_token` | 上の表 | 認証からやり直す |
| 4003 `forbidden` | 上の表 | project の `owner` に頼む |
| 4013 `db_unavailable` | 上の表 | 間を空けてつなぎ直す |
| 1002、1007 | WebSocket の規則に合わない、文字の一通が UTF-8 でない | 送る側を直す |
| 1009 | 一通が 100 MiB を超えた | 小さくする |
| 1006 (閉じる通知が無い) | `pong` が来ない、下の溜まりの上限を超えた、Praeforma が止まった | 間を空けてつなぎ直す |

### 大きさと生存確認

- 一通は 100 MiB まで。処理を待つ分と、相手が読まずに溜まった送信の分は、それぞれ一つの接続で 256 MiB まで。超えたら切る。
- `ping` は 30 秒ごと。次の `ping` の時までに `pong` が来ていなければ切る。相手が黙ってから切れるまでは 30〜60 秒になる。
  WebSocket の制御の pong では足りない。**JSON の `pong` を返すこと。**
- `auth` を送らない接続には、`ping` も期限も無い。つないだままになる。
- 証明を確かめるのは `auth` の一度だけ。後で証明の期限が切れても、接続は続く。

### 状態

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| つないだだけ | `auth`。証明が正しい | `edit_sessions` に足す (書けなくても続ける) | 参加中 | `hello`、全員に `presence` | 不要 |
| つないだだけ | `auth` でない JSON の一通、正しくない証明、メンバーでない、役割を引けない | 無し | 閉じた | `error`、4001、4002、4003、4013 | つなぎ直す |
| 参加中 | `op`。`owner`、`planner`、`designer` でない | 無し | 参加中 | 送った人に `forbidden` | カーソルと受け取りは続く |
| 参加中 | `op` | `edit_ops` に足し、ほかの参加者へ配る | 参加中 | 送った人へは無し | 出し直すと、もう一つ増えて配られる |
| 参加中 | 切断、`pong` が来ない | `disconnected_at` を書く | 閉じた | 残りの全員に `presence` | つなぎ直すと、新しい `session_id` になる |
| 参加中 | Praeforma が止まる | 無し。`disconnected_at` は空のまま残る | 閉じた | 1006 | 起動を待ってつなぎ直す |

### 受け入れケース

| 入力・状況 | 期待結果 |
|---|---|
| 二人が同じ project に入り、一人が `op` を送る | もう一人にだけ `op` が届き、`edit_ops` が一つ増える |
| 最初に `cursor` を送る | `auth_required` の `error` の後、4001 で閉じる |
| メンバーでない人が `auth` を送る | `forbidden` の `error` の後、4003 で閉じる |
| `viewer` が `op` を送る | 本人にだけ `forbidden`。接続は続き、誰にも届かない |
| DB に繋がらない間に `op` を送る | `id: null`、`created_at: null` で配られる |
| 参加した後、何も返さない | 60 秒までに切れ、残りの人に `presence` が届く |
