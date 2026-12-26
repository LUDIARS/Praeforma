---
title: Praeforma の API の共通の決まり
type: interface
service: praeforma
domain: native-server
status: current
---

# API の共通の決まり

どの API にも当てはまる決まりを書く。一つずつの API は [一覧](../README.md) から引く。
各 API の節は、ここと違う点だけを書く。書いていない行は、ここの値になる。

実装は `native/` (C++)。Node の `server/` は、同じ動きを保つ移行元として残っている。根拠の行は C++ 側を指す。

## 既定の値

| 項目 | 既定 |
|---|---|
| 版 | 1。応答の項目の追加は互換、項目の削除と意味の変更は互換でない。版を運ぶ項目は今の HTTP には無い |
| 認証 | 個人用モードは固定の利用者 `local-reviewer`。複数人モードは `Authorization: Bearer <PASETO V4>` (Cernere 発行)。発行の時刻 (`iat`) と有効になる時刻 (`nbf`) は 10 秒先まで通す。期限はずれを許さない。`/api/health` だけは認証しない |
| 認可 | `{pid}` を持つ API は、`project_members` の役割で決める。役割は `owner`、`planner`、`designer`、`programmer`、`reviewer`、`viewer` |
| `waitMs` | 1000 (宣言。計った値ではない) |
| 使う相手 | `browser` は `web/` の画面 |
| 同時に進める数 | API ごとの上限は無い。サービス全体で HTTP の作業スレッドは 48 (`native/src/pf/http/app.cpp`) |
| 要求の大きさ | 全体で 16 MiB。狭い上限を持つ API は、その節に書く |
| 応答 | `application/json`。画像、Markdown、Mermaid を返す API は、その節に書く |

- `GET` の口は `HEAD` でも受ける。末尾の `/` や空の段を含む path は、別の path として 404 になる。
- どの応答にも `cache-control: no-store` を付ける。
- 時刻は ISO 8601 の UTC、ID は特に書かなければ ULID (26 文字) の文字列。
- 「差し替え」と書いた `PUT` は、送った一覧で全体を置き換える。送らなかった行は消える。

## 口の出どころの確認

個人用モードでは認証が無いので、`Origin` で守る (`native/src/pf/http/middleware.cpp`)。

| 要求 | 扱い |
|---|---|
| `Origin` が自分の口、`PRAEFORMA_PUBLIC_URL`、`PRAEFORMA_ALLOWED_ORIGINS` のどれか | 通す |
| それ以外の `Origin` | 403 `local_origin_rejected` |
| `GET`、`HEAD`、`OPTIONS` で `Origin` が無い | 通す |
| 書き込みで `Origin` が無い | 403 `local_origin_required`。**サービスから書き込むときも、自分で `Origin` を付ける** |

複数人モードではこの確認をせず、`access-control-allow-origin: *` を返す。

## 共通のエラー

形は `{ "error": 文字列, "detail"?: 何でも }`。`retryable` に当たる項目は、今の応答には無い。
各 API の表の「再試行」は、同じ要求をそのまま出し直してよいかどうかを示す。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 401 | `unauthorized` | 複数人モードで証明が無い | 不可 | 認証からやり直す |
| 401 | `invalid_token` | 証明を検証できない、失効している | 不可 | 認証からやり直す |
| 403 | `local_origin_rejected`、`local_origin_required` | 上の「口の出どころの確認」 | 不可 | `Origin` を直す |
| 403 | `role_required` | `{pid}` のメンバーでない、役割が足りない、**または project が無い** | 不可 | 権限と `{pid}` を確かめる |
| 404 | `project_not_found` | メンバーだが、project が消されている。**この確認をしない API もあり、その API は消した project でも答える** (各文書の冒頭に書く) | 不可 | 一覧を読み直す |
| 400 | `invalid_limit`、`invalid_offset` | ページの指定が整数でない、範囲の外 | 不可 | 要求を直す |
| 400 | `invalid_value` | 値の確かめは通ったが、DB が受けられない値 (大きすぎる整数、整数の所の小数、NUL 文字) | 不可 | 要求を直す |
| 409 | `already_exists` | 重ならないはずの名前や番号が、もうある。同時に二度送ったときも含む | 不可 | 一覧を読み直す |
| 409 | `reference_conflict` | 指した相手が無い、または消す物をほかの行が指している | 不可 | 読み直して要求を直す |
| 409 | `write_conflict` | ほかの書き込みと待ち合いになり、DB が取り消した。何も残らない | 可 | そのまま出し直す |
| 413 | `payload_too_large` | API ごとの本文の上限を超えた。上限のある API は、その節に書く | 不可 | 本文を小さくする |
| 500 | `internal_error` | 中の失敗 | 可 | 時間を置く |
| 500 | `db_unavailable` | 起動の時に DB へ繋がらなかった。後から繋がっても、再起動するまで続く | 不可 | DB を直して再起動する |

口が無い path は、JSON ではなく `404 Not Found` の文字列を返す。本文が JSON として読めないときは、その API の
`invalid_*` を返す。書き込みの検証の失敗では、`detail` に `{ formErrors, fieldErrors }` を入れる。

## ページ

`limit` は既定 50、上限 200 (超えた分は 200 に丸める)。`offset` は既定 0。どちらも整数で渡す
(小数は 400)。応答は `{ items, limit, offset }` を基本とし、全体の件数を返す API は `total` を足す。
違う形の API は、その節に書く。

## 版の食い違いの検出

読んだ時の番号を書き込みに入れ、違えば 409 とする API がある。番号の名前は API ごとに違う (`prev_version`、
`expectedRevision`、`expected_revision`)。番号を取らない API は、後から書いた方が残る。

## 記録

- 書き込みの多くは `audit_log` に残す。記録に失敗しても、書き込みは成功として答える (`record_audit`、`native/src/pf/http/api.cpp`)。
  残さない書き込みもあり、断片、スプリント、案の確定、仕様修正タスク、参照、指摘、グラフの節と辺などがこれに当たる。
- 仕様の追加・更新・削除、制約の追加・更新・削除、目指す価値の保存、ビジュアルの更新・削除の口が成功すると、企画概要書の
  自動更新を予約する (`native/src/pf/events/material.cpp`)。案の確定や、会話の提案の反映で仕様が変わったときは、予約しない。
- Concordia が設定されていれば、変更の知らせを送る ([外へ送る知らせ](../integrations.md#外へ送る知らせ))。
- 予約も知らせも応答を待たせず、失敗しても応答は変わらない。

## チェーンの API

`チェーン` と書いた API は、[ステートフルプロセスチェーン](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md)
に載せる計画の定義で、動いているのは [`spec.structure.compose`](../service-link.md#体系の組み立て) だけである。ほかの今動いている口は、各節の「切り替え」に書く。

- サービス間の操作の番号は [service-link.md](../service-link.md) に置く。そこに無いチェーンの番号は未割り当て。HTTP と WebSocket での運び方は、仕様の「未確定」が決まるまで実装しない。
- 相手の資格、利用者の証明、受付、読み直し、取消、期限の扱いは、仕様に従う。
- 要求を拒否する code は、上の「共通のエラー」と同じ条件に、次の名前を使う。

| `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|
| `PF_UNAUTHENTICATED` | 0 | 資格か利用者の証明を検証できない | 認証からやり直す |
| `PF_FORBIDDEN` | 0 | project を読めない、役割が足りない、project が無い | 権限を確かめる |
| `PF_INVALID_ARGUMENT` | 0 | 要求の表に合わない | 要求を直す |
| `PF_NOT_FOUND` | 0 | 要求が指す対象が無い | 一覧を読み直す |
| `PF_CONFLICT` | 0 | 対象の番号が、要求の番号と違う | 読み直して出し直す |
| `CHAIN_BUSY` | 1 | 同時に進める数の上限 | 時間を置いて、同じ要求を出し直す |
| `PF_UNAVAILABLE` | 1 | DB を使えない | 時間を置く |

LLM (`claude` の子プロセス) を待つ単位は、次の `error.kind` を共通に使う。

| `error.kind` | `retryable` | 条件 | 今の HTTP の `error` |
|---|---|---|---|
| `llm-unavailable` | 真 | 起動できない | `llm_unavailable`、`llm_spawn_failed`、`*_writer_unavailable` |
| `llm-failed` | 真 | 終了コードが 0 でない、出力が大きすぎる | `llm_failed`、`llm_output_too_large`、`*_generation_failed`、`*_generation_too_large` |
| `llm-bad-output` | 真 | 出力が決めた形でない | `llm_no_json`、`llm_bad_json`、`invalid_*_response` など |
| `llm-timed-out` | 真 | 上限の 120 秒を過ぎた | `llm_timeout`、`*_generation_timeout` |

どの単位でも、次の三つを共通に使う。

| `error.kind` | `retryable` | 条件 |
|---|---|---|
| `upstream-timed-out` | 真 | LLM と Anatomia のほかの相手が、単位の上限までに答えない |
| `result-too-large` | 偽 | 結果が、チェーンの一つの値の上限 (256 KiB) を超える |
| `internal-error` | 真 | DB の失敗など、上のどれでもない |

状態の `timed_out` は、チェーン全体の完了の期限で打ち切ったときだけに使う。単位ごとの上限を過ぎたときは `failed` とする。

Anatomia を呼ぶ単位は、次を共通に使う。

| `error.kind` | `retryable` | 条件 | 今の HTTP の `error` |
|---|---|---|---|
| `anatomia-unconfigured` | 偽 | 接続先が設定されていない | 503 `anatomia_unconfigured` |
| `anatomia-repo-unset` | 偽 | project に Anatomia の番号が無い、番号として使えない形 (`/` を含むなど) | 409 `anatomia_repo_unset`、400 `bad_anatomia_repo` |
| `anatomia-unreachable` | 真 | 届かない | 502 `anatomia_unreachable` |
| `refused` | 相手の code による | 相手が要求を拒否した。登録が無い project もこれになる (`ANATOMIA_FORBIDDEN`) | 404 `anatomia_project_not_found`、502 `anatomia_failed` |
| `child-failed` | 相手による | 相手の仕事が失敗した。どこで失敗したかは、下に写した行で分かる | 502 `anatomia_failed`、`anatomia_upstream_failed` |
| `anatomia-bad-result` | 偽 | 相手の結果が、決めた形でない | 502 `anatomia_bad_payload` |

- 呼び出しの単位の上限は 300 秒とし、相手に `deadline` で渡す。今の HTTP の待ちは 15 秒で、内容が変わった大きな repo では足りない
  (Anatomia の担当の実測で、4,810 ファイルの初めての解析が 145〜173 秒)。短く切ると、解析が終わらないまま毎回やり直しになる。
- 相手が足した単位の行は、呼び出し元にそのまま見せず、`name`、`status`、`error` と、各 API の節に書いた `result` だけを写す。

## WebSocket

`/ws/edit` の契約は [collab.md](../collab.md) に置く。
