---
title: ほかのサービスから呼ぶ API
type: interface
service: praeforma
domain: service-link
status: current
---

# ほかのサービスから呼ぶ API

登録したサービスが、サービス間の接続の上で Praeforma を読み書きするための API を定める。運び方は AIFormat の
[サービス間 transport](https://github.com/LUDIARS/AIFormat/blob/main/protocol/service-transport.md) の版 4 (`ludiars-service/4`。前の版の相手とはつながらない。共通の実装は LUDIARS/Celeritas)、
相手の確かめ方は Cernere の [サービス間の接続の API](https://github.com/LUDIARS/Cernere/blob/main/spec/interface/service-link.md) に従う。

実装は `native/src/pf/areas/a12_service_link/`。C++ 版だけにある。**今の HTTP の口はそのまま残り、動きも変わらない。**

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`project.list`](#project-の読み取り) | `0x0601` | 単発 | 1000 / - | なし | `Ac`、`Cc` |
| [`project.read`](#project-の読み取り) | `0x0602` | 単発 | 1000 / - | なし | `Cc` |
| [`spec.list`](#仕様の読み取り) | `0x0603` | 単発 | 1000 / - | なし | `Ac` |
| [`spec.read`](#仕様の読み取り) | `0x0604` | 単発 | 1000 / - | なし | `Ac` |
| [`spec.fragment.list`](#断片目指す価値タスクの読み取り) | `0x0605` | 単発 | 1000 / - | なし | `Cc` |
| [`ux.goal.read`](#断片目指す価値タスクの読み取り) | `0x0606` | 単発 | 1000 / - | なし | `Cc` |
| [`revision.task.list`](#断片目指す価値タスクの読み取り) | `0x0607` | 単発 | 1000 / - | なし | `Ac` |
| [`spec.structure.compose`](#体系の組み立て) | `0x0608` | チェーン | 1000 / 450000 | あり | `Cc` |
| [`spec.fragment.create`](#書き込み) | `0x0609` | 単発 | 1000 / - | あり | `Cc` |
| [`spec.proposal.decide`](#書き込み) | `0x060a` | 単発 | 1000 / - | あり | `Cc` |
| [`revision.task.update`](#書き込み) | `0x060b` | 単発 | 1000 / - | あり | `Ac` |
| [`ux.evidence.create`](#書き込み) | `0x060c` | 単発 | 1000 / - | あり | `Au` |

副作用のある 5 つは、`PRAEFORMA_SERVICE_LINK_WRITES` を設定したときだけ開く。

「使う相手」は、今 HTTP で呼んでいて、ここへ移る予定の相手である。まだどれも移っていない。
契約の番号 `0x06` と、操作と error の番号は、AIFormat の台帳へ登録するまでの仮の割り当てとする。

## 待受

`PRAEFORMA_SERVICE_LINK_KEY` を設定したときだけ開く。

| 環境変数 | 必須 | 内容 |
|---|---|---|
| `PRAEFORMA_SERVICE_LINK_KEY` | 開くなら必須 | 自分の Ed25519 の秘密鍵 (PEM。改行は `\n` でもよい)。機密 |
| `PRAEFORMA_SERVICE_LINK_CERNERE_KEYS` | 必須 | Cernere の公開鍵の指紋 (SHA-256 の小文字の hex 64 桁)。鍵を入れ替える間だけ、カンマで区切って 2 つ |
| `PRAEFORMA_SERVICE_LINK_CLIENT_ID`、`PRAEFORMA_SERVICE_LINK_CLIENT_SECRET` | 必須 | Cernere の登録の client id と secret。後の方は機密 |
| `PRAEFORMA_SERVICE_LINK_CERNERE_URL` | 任意 | Cernere が別の PC に居るときの `wss://…`。無ければ同じ PC だけを探す |
| `PRAEFORMA_SERVICE_LINK_PORT` | 任意 | 別の PC から受ける port。無ければ同じ PC からだけ受ける。`PRAEFORMA_PORT` とは別にする |
| `PRAEFORMA_SERVICE_LINK_WRITES` | 任意 | `1` なら、[書き込み](#書き込み)と[体系の組み立て](#体系の組み立て)を受ける。既定は受けない |
| `PRAEFORMA_SERVICE_LINK_OWNER` | 任意 | 個人用モードの持ち主とみなす、Cernere の利用者の ID。個人用モードで、上の `1` があるときだけ設定できる。無ければ、個人用モードでは書き込みをすべて断る |
| `PRAEFORMA_SERVICE_LINK_CONCORDIA` | 任意 | `1` なら、Concordia への[委託](integrations.md#concordia-への道)をこの接続で送る。既定は送らない |
| `PRAEFORMA_SERVICE_LINK_CONCORDIA_URL` | 任意 | Concordia が別の PC に居るときの `wss://…`。無ければ同じ PC だけを探す。上の `1` が要る |
| `PRAEFORMA_SERVICE_LINK_NAME` | 任意 | Cernere の登録での自分の名前 (`storage_slug`)。既定は `praeforma` |

- 書き込みを受けるときは、起動の時に[チェーンの台帳](../schema/service-chains.md)を読む。読めなければ、同じ要求を二度動かさないために起動を止める。
- 値が足りない、壊れている、鍵が無いのにほかの値がある、名前か port が使用中のときは、起動を止める。値はログに出さない。
- 起動すると、自分の鍵の指紋を `[service-link] listening. key …` と出す。Cernere に登録した値と見比べる。
- Cernere に届かなくても起動し、つながるまで開き直す。相手の一覧が一度も届かない間は、どのサービスも認めない。
- 止めるときは、受けた要求に答え終えるのを 1 秒まで待ってから、接続を閉じる。

## 呼ぶ相手

| 相手 | 操作 | 使う所 | 条件 |
|---|---|---|---|
| Concordia (`concordia`) | `delegation.submit` (`0x0c01`)、`delegation.read` (`0x0c03`)。版 1 | [委託](integrations.md#concordia-への道) | `PRAEFORMA_SERVICE_LINK_CONCORDIA=1`。Cernere の登録で、`praeforma` から `concordia` を呼んでよい組が要る |

- 資格は Cernere から相手ごとに受け取り、期限まで使い回す。相手が断ったら、取り直して一度だけやり直す。
- 利用者の証明は付けない。

## 共通の決まり

- **認証:** 接続の相手は登録した鍵で、要求は `serviceAuth` で、要求ごとに確かめる。
  書き込みには、[利用者の証明](https://github.com/LUDIARS/Cernere/blob/main/spec/interface/service-link.md) (`subjectAuth`) も要る。
  Praeforma 宛てで、呼んだサービスとその鍵に結び付き、`actions` に操作の名前が入っていて、ログインが続いている物だけを認める。
  読み取りに利用者の証明が付いていれば断る。
- **認可 (読み取り):** Cernere の登録で、相手から `praeforma` を呼んでよい組と、相手の権限 `praeforma:read` の両方が要る。
  権限のある相手は、**消していないすべての project** を `viewer` と同じ範囲で読める。project ごとに分ける仕組みは無い。
- **認可 (書き込み):** 同じ組と、相手の権限 `praeforma:write` が要る。そのうえで、証明の利用者がその project でできることだけができる。
  役割は、HTTP の口と同じく project のメンバーの表で決まる。個人用モードでは `PRAEFORMA_SERVICE_LINK_OWNER` の利用者だけを、いつもの一人の利用者として扱う。
- **副作用のある操作:** 下の「書き込み」の決まりは、体系の組み立てにも当てはまる。
- **要求:** `contractVersion` は 1。`params` は下の表の項目 (チェーンでは `ctx` も) だけの map で、知らない key は断る。読み取りの文字列は 1〜256 bytes、整数は 0 以上。
- **応答:** 同じ名前の HTTP の口の本文と同じ項目の map。同じ関数を呼ぶので、並びも絞り込みも同じになる。読み取りの `canEdit` は `false`。
  受け手は、知らない key を読み飛ばす。
- **小数:** transport は小数を運べないので、仕様の行の `measurements[].observed.value` と `contracts[].reward.amount` は、
  整数のときも 10 進の文字列 (`"0.5"`、`"3"`) で返す。`null` はそのまま。
- **大きさ:** 応答が 1 MiB に収まらなければ `PF_RESULT_TOO_LARGE` を返す。`limit` を減らして読み直す。
- **同時に進める数:** 4。それを超えた要求は順番を待つ。一つの接続で答えを待つ要求が 64 を超えると `PF_BUSY`。

## エラー

| 番号 | `code` | `retryable` | 条件 | 復旧 |
|---|---|---|---|---|
| `0x0601` | `PF_VERSION_UNSUPPORTED` | 0 | `contractVersion` が 1 でない | 部品を上げる |
| `0x0602` | `PF_UNAUTHENTICATED` | 0 | 資格を確かめられない、呼んでよい組が無い、書き込みの利用者の証明が無いか認められない、読み取りに証明が付いている | 資格と証明を取り直す。続くなら登録を確かめる |
| `0x0603` | `PF_INVALID_ARGUMENT` | 0 | 要求の表に合わない、値が範囲の外、書き込みの本文が大きすぎる | 要求を直す |
| `0x0604` | `PF_FORBIDDEN` | 0 | 相手の権限が無い、project が無いか消されている、利用者の役割が足りない、個人用モードの持ち主でない | 権限と `project` と利用者を確かめる |
| `0x0605` | `PF_NOT_FOUND` | 0 | project の中に、指した物が無い | 一覧を読み直す |
| `0x0606` | `PF_CONFLICT` | 0 | 対象の番号が違う、同じ番号で違う内容を送った、もう記録してある | 読み直して出し直す |
| `0x0607` | `PF_BUSY` | 1 | 答えを待つ要求が多すぎる | 時間を置く |
| `0x0608` | `PF_UNAVAILABLE` | 1 | 中の失敗。起動の時に DB へ繋がらなかったときと、待っても変わらない失敗では 0 | 1 なら時間を置く。0 なら Praeforma の側を直す |
| `0x0609` | `PF_RESULT_TOO_LARGE` | 0 | 応答が 1 MiB か、値の数の上限 (65536) を超える | `limit` を減らす |

`message` には、同じ条件の HTTP の `error` (`role_required` など) が入ることがある。処理の分岐には使わない。

## project の読み取り

| 操作 | 要求の項目 | 応答 |
|---|---|---|
| `project.list` | `limit?`、`offset?` (整数)、`q?`、`team?` (文字列) | [HTTP の `project.list`](projects.md#projectlist) と同じ。メンバーである物だけでなく、消していないすべての project |
| `project.read` | `project` (Id) | [HTTP の `project.read`](projects.md#projectread) と同じ |

| 入力・状況 | 期待結果 |
|---|---|
| だれもメンバーでない project | どちらの操作でも読める |
| 消した project | 一覧に出ない。番号で読むと `PF_FORBIDDEN` |

## 仕様の読み取り

| 操作 | 要求の項目 | 応答 |
|---|---|---|
| `spec.list` | `project` (Id)、`limit?`、`offset?`、`status?` | [HTTP の `spec.list`](specs-domains.md#speclist) と同じ |
| `spec.read` | `project`、`spec` (Id) | [HTTP の `spec.read`](specs-domains.md#specread) と同じ |

| 入力・状況 | 期待結果 |
|---|---|
| 計測の実測値が 0.5 の仕様 | `observed.value` は `"0.5"` |
| 別の project の仕様の番号 | `PF_NOT_FOUND` |
| 1 件 600 KB の仕様が 2 件 | `limit` なしでは `PF_RESULT_TOO_LARGE`、`limit` が 1 なら読める |

## 断片、目指す価値、タスクの読み取り

| 操作 | 要求の項目 | 応答 |
|---|---|---|
| `spec.fragment.list` | `project`、`limit?`、`offset?`、`disposition?` | [HTTP の `spec.fragment.list`](spec-structure.md#specfragmentlist) と同じ |
| `ux.goal.read` | `project` | [HTTP の `ux.goal.read`](ux-design.md#uxgoalread) と同じ |
| `revision.task.list` | `project`、`limit?`、`offset?`、`status?`、`layout?` (Id) | [HTTP の `revision.task.list`](reviews.md#revisiontasklist) と同じ |

| 入力・状況 | 期待結果 |
|---|---|
| `disposition` が決めた値でない | `PF_INVALID_ARGUMENT` |

## 書き込み

どれも一つの transaction で書き、断ったときは何も書かない。

| 操作 | 要求の項目 | 応答と値域 |
|---|---|---|
| `spec.fragment.create` | `project` (Id)、`content`、`sourceEventId` | [HTTP の `spec.fragment.create`](spec-structure.md#specfragmentcreate) と同じ |
| `spec.proposal.decide` | `project`、`proposal` (Id)、`rejectedChanges` | [HTTP の `spec.proposal.decide`](spec-structure.md#specproposaldecide) と同じ |
| `revision.task.update` | `project`、`task` (Id)、`expectedRevision`、`status?`、`assignee?`、`resolutionNote?`、`externalRef?` | [HTTP の `revision.task.update`](reviews.md#revisiontaskupdate) と同じ |
| `ux.evidence.create` | `project`、`scenario` (Id)、[HTTP の要求](ux-design.md#uxevidencecreate)の項目 | [HTTP の `ux.evidence.create`](ux-design.md#uxevidencecreate) と同じ |

- **大きさ:** `project` などの番号を除いた項目の合計で、256 KiB、値の数 60000 まで。`payload` の入れ子は 14 段まで。HTTP の口の上限がそれより小さければ、そちらに従う。
- **小数:** `ux.evidence.create` の `payload` に小数は入れられない。文字列にして送る。
- **答えを受け取れなかったとき:** 書けたかどうかは分からない。同じ要求を送り直せば二重には書かない。`spec.fragment.create` は前の断片を返し、
  ほかの 3 つは、書けていれば `PF_CONFLICT` を返すので、読み直して確かめる。
- **ログアウト:** 利用者のログインが失効すると、期限の前の証明でも次の要求から断る。受けた後の書き込みは最後まで進める。

| 入力・状況 | 期待結果 |
|---|---|
| 証明が無い、ほかの操作の証明、ほかのサービスに出した証明、期限の切れた証明 | `PF_UNAUTHENTICATED` |
| その project で `viewer` の利用者、メンバーでない利用者 | `PF_FORBIDDEN` |
| 個人用モードで、`PRAEFORMA_SERVICE_LINK_OWNER` が無いか、違う利用者 | `PF_FORBIDDEN` |
| 同じ断片を二度送る | 二度目は `replayed: true`。断片は一つ |
| `PRAEFORMA_SERVICE_LINK_WRITES` が無い | transport の「知らない操作」 (`0x0002`) |

## 体系の組み立て

`spec.structure.compose` は、要求、チェーンの形、結果、失敗の理由を [spec.structure.compose](spec-structure.md#specstructurecompose) に置く。
ここには、サービス間の接続に載せた分だけを書く。`ReadChain` (`0x0401`) と `CancelChain` (`0x0402`) も一緒に開く。

- **証明:** 始めるときは `actions` に `spec.structure.compose` が要る。`ReadChain` と `CancelChain` では、始めた利用者の証明であればよい。
- **役割:** その project の `owner` か `planner`。始める前に、project とスプリントがあるかも確かめる。
- **混み具合:** 同じ project の組み立てが動いているか、全体で 4 つ動いていれば `CHAIN_BUSY`。ほぼ同時に出した二つがどちらも受け付けられたときは、
  後の方の根が `busy` で `failed` になる (`retryable` は真、副作用は無い)。新しい `chain` で出し直す。
- **ログアウト:** 始めた利用者のログインが失効すると、仕事は続くが、結果は送らない。入り直して `ReadChain` で受け取る。
- **Anatomia:** コードのシーングラフを呼ぶ段 (`code-scenes`) はまだ無い。`code` はいつも `unconfigured` になる。
- **再起動:** 途中だったチェーンは `interrupted` で `failed` になる。LLM は呼び直さない。
- **DB が無いとき:** 起動の時に DB へ繋がらなかったら、`PF_UNAVAILABLE` (`retryable` は 0) で断る。

| 入力・状況 | 期待結果 |
|---|---|
| 同じ `chain` と `call` で出し直す | 今の封筒。案は増えない |
| 動いている間に、同じ project で別の `chain` を始める | `CHAIN_BUSY`。一つ目は続く |
| ほかの利用者が `ReadChain` を送る | `CHAIN_NOT_FOUND` |
| LLM の途中で取り消す | 根は `cancelled`。案は増えない |
| LLM の途中で再起動し、`ReadChain` を送る | 根は `failed`。`structure` の理由は `interrupted` |

## まだ載せていないもの

| 今の HTTP の口 | 理由 |
|---|---|
| `spec.proposal.read` | 資料の全体を含み、1 MiB を超えることがある。小さく分ける形を決めてから載せる |
| `revision.task.read`、`revision.task.image.read`、`ux.workspace.read`、`export.model.read` | 小数か画像を含む。形を決めてから載せる |
| `review.manifest.read` | Actio を呼び返す。[重ね表示](reviews.md)をチェーンにするときに、呼び返さない形へ変える |
