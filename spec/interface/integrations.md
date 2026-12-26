---
title: Notion・Concordia・ブランチの写しの API
type: interface
service: praeforma
domain: management-events
status: current
---

# Notion・Concordia・ブランチの写しの API

Praeforma が外のサービスと git を相手にする API を定める。Notion のボードとの同期、Concordia への実装の依頼、
各ブランチに置いた設計データの写しとの比較、の三つである。最後に、応答とは別に Concordia へ送る
[知らせ](#外へ送る知らせ) を書く。機能の要件は [notion-sync.md](../feature/notion-sync.md)、
[screen-flow.md](../feature/screen-flow.md) の 6 章、[branch-snapshot.md](../feature/branch-snapshot.md)、
[cc-management-events.md](../feature/cc-management-events.md) にある。

各節に書いていない項目とエラーは [共通の決まり](api/README.md) に従う。口の `…` は `/api/projects/{pid}` を指す。
実装は `native/src/pf/areas/` の `a04_notion_sync/`、`a08_management/`、`a10_acceptance_events/`
(`branch_snapshot`、`snapshot_git`、`snapshot_files`)。

- この文書の書き込みは、`delegation.create` だけが `audit_log` に残る。
- Notion の API は、読み取りも含めて `owner` と `planner` だけが呼べる。

## notion-sync.status.read

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、同期の設定、token の有無、直近の結果、応答の分からない配送を読む |
| 口 | `GET …/notion-sync` |
| 認可 | `owner`、`planner` |
| 副作用 | なし。Notion は呼ばない |
| 使う相手 | `browser` |

要求の項目は無い。応答は次のとおり。

| 項目 | 型 | 内容 |
|---|---|---|
| `config` | `{ dataSourceId, team, autoSync }` か null | 保存した設定。`dataSourceId` は小文字のハイフンつき UUID |
| `tokenConfigured` | 真偽 | サーバーに `PRAEFORMA_NOTION_TOKEN` があるか |
| `periodicEnabled` | 真偽 | `PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS` が 0 より大きいか |
| `lastStatus` | 文字列 | `idle`、`ok`、`notion_delivery_held`、`notion_rate_limited`、`notion_outcome_uncertain`、`notion_sync_failed`、`notion_token_unconfigured`、`notion_http_<状態の番号>` |
| `lastRunAt` / `retryAt` | 時刻か null | 最後に終わった時刻と、429 の後に送れるようになる時刻 |
| `uncertain` | `{ kind, entityId, pageId, sourceUrl }[]` | 作成を送ったが、相手に届いたか分からない配送。件数の上限は無い |

`lastStatus` は終わった時にだけ書く。同期の途中は、前の値のまま見える。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 設定が無い | `config` は null、`lastStatus` は `idle`、`uncertain` は空 |
| `viewer` が読む | 403 `role_required` |

## notion-sync.settings.replace

| 項目 | 内容 |
|---|---|
| 目的 | 同期するデータソースとチームを決め、定期の同期を切り替える |
| 口 | `PUT …/notion-sync` |
| 認可 | `owner`、`planner` |
| 副作用 | 設定を書く。設定した人を、定期の同期を動かす人として記録する |
| 使う相手 | `browser` |
| 要求の大きさ | 4 KiB |
| 同時に進める数 | 同じ project の同期、設定、作成の保留の解除を合わせて 1。サービス全体で 10 |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `dataSourceId` | 文字列 | 必須 | 32 桁の 16 進か、ハイフンつきの UUID。頭に `collection://` があってもよい |
| `team` | 文字列 | 必須 | 1〜100 字 (前後の空白は除く)。Notion の「チーム」の値 |
| `autoSync` | 真偽 | 必須 | |

知らない項目は拒否する。応答は [`notion-sync.status.read`](#notion-syncstatusread) と同じ。Notion に繋いで確かめることはしない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_notion_settings` | 要求の形が違う (`detail` は無い) | 不可 | 要求を直す |
| 409 | `notion_board_team_in_use` | 別の project が、同じデータソースと同じチームを使っている | 不可 | チームを変える |
| 409 | `notion_sync_busy` | 同じ project で同期か設定が進んでいる、またはサービス全体で 10 件が進んでいる | 可 | 終わるのを待つ |

| 入力・状況 | 期待結果 |
|---|---|
| ハイフンの無い ID を送る | 200。`config.dataSourceId` はハイフンつきになる |
| 同期の途中に送る | 409 `notion_sync_busy`。設定は変わらない |

## notion-sync.run

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 人が Notion のカードを断片に取り込み、仕様とスプリントをカードとして公開する |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | あり。断片を足す。Notion にカード、ブロック、コメントを書く。配送の記録と、直近の結果を書く。取り込んだ断片ごとに [知らせ](#外へ送る知らせ) を送る |
| 使う相手 | `browser`。定期の同期も、中で同じ処理を使う |
| `waitMs` | 1000 |
| `timeoutMs` | 735000。`after` でつながる単位の上限 (5 + 240 + 120 + 240 + 120 秒) に、終わりの記録の 10 秒を足した。今は全体の上限が無い |
| `retainMs` | 3600000 |
| `durable` | `true`。配送の記録があるので、再起動の後は続きを進めず `failed` (`interrupted`) で終え、次の同期が残りを送る |
| `cancel` | `cooperative`。待っている Notion への要求を打ち切る |
| 同時に進める数 | project ごとに 1、サービス全体で 10。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 同期を設定した project |

### チェーンの形

```text
notion-sync
├─ check                                 設定、token、待ち時間を確かめる
├─ import        after check             カードを断片に取り込む
├─ dispositions  after import            取り込んだ断片の統合か棄却を、元のカードにコメントする
├─ specs         after dispositions      仕様をカードとして公開する
└─ sprints       after specs             スプリントをカードとして公開する
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `check` | - | 必須 | `team:文字列, autoSync:真偽` | `board-unconfigured`、`token-unconfigured` (どちらも再試行不可)、`rate-limited` (再試行可、`retryAfterMs` つき) | 自分 | DB の読み取り。上限 5 秒 |
| `import` | `check` | 必須 | `pages:整数, imported:整数` | 下の「Notion の失敗」。副作用は `partial` (取り込んだ断片は残る) | Notion | 計っていない。上限 240 秒 |
| `dispositions` | `import` | 必須 | `reported:整数, held:整数, rejected:整数` | 同上 | Notion | 計っていない。上限 120 秒 |
| `specs` | `dispositions` | 必須 | `published:整数, held:整数, rejected:整数` | 同上 | Notion | 計っていない。上限 240 秒 |
| `sprints` | `specs` | 必須 | `published:整数, held:整数, rejected:整数` | 同上 | Notion | 計っていない。上限 120 秒 |

| `error.kind` | `retryable` | 条件 | 今の HTTP の `error` |
|---|---|---|---|
| `rate-limited` | 真 | 429。待ち時間は `retry-after` に従い、同じ token を使うすべての project で共有する | 429 `notion_rate_limited` |
| `source-refused` | 偽 | カードの一覧や本文の読み取りが、408、409、429 以外の 4xx で断られた | 502 `notion_rejected` |
| `outcome-uncertain` | 真 | 1 回の要求が 15 秒で終わらない、切れた、408、409、5xx、応答の形が違う | 502 `notion_outcome_uncertain` |
| `sync-failed` | 真 | 中の失敗 | 500 `notion_sync_failed` |

- 深さは 2、単位の数は 6。カードを一枚ずつ単位にせず、件数を結果に書く。
- 四つの仕事は順に進める。Notion の回数の制限を一つの token で分け合うので、並列にしても速くならない。
  `dispositions` は、`import` が見つけたカードにだけ書くので、`import` を待つ。
- 一件の配送が 4xx で断られても、残りの配送は続け、`rejected` に数える。429 と、結果の分からない失敗では、その単位を終える。
- `held` は、送らずに残した配送の数。人の確認が要る物 ([配送の状態](#配送の状態)) と、カードが消された、別のチームかボードへ移された物を合わせる。
- 途中の結果は確定した物で、取り消しても残る。残った配送は次の同期が拾う。
- Notion を待つ間、読み書きのための DB の接続は持たない。project の鍵のための接続を 1 本だけ、終わるまで持つ。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。

| 項目 | 型 | 内容 |
|---|---|---|
| `imported` / `published` / `reported` / `held` | 整数 | 取り込んだ断片、公開したカード、書いたコメント、送らずに残した配送 |
| `rejectedStatus` | 整数か null | 断られた配送のうち、最初の状態の番号 |

要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) と、チェーンの仕様の code を使う。根の失敗は `child-failed` で、
どの単位が失敗したかは `trace` で分かる。

### 状態と受け入れケース

受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

#### 配送の状態

一枚のカードか、一つのコメントが一つの配送である。鍵は project、データソース、種類 (`spec`、`sprint`、`disposition`)、対象の ID。
コメント (`disposition`) では、下の「出典の URL が一致するカード」を「同じ断片の印で始まるコメント」と読み替える。

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| 未配送 | 同期。カードがまだ無い | 先に「作成を送った」と書いてから作る | 作成の結果が不明 | 成功したら続けて配送済みへ | - |
| 作成の結果が不明 | Notion が応答し、カードができた | カードの ID を書き、本文を書く | 配送済み | `published`、`reported` に 1 | 不要 |
| 作成の結果が不明 | Notion が 4xx か 429 で断った | 印を戻す | 未配送 | `rejected` に 1、429 なら同期を終える | 次の同期 |
| 作成の結果が不明 | 次の同期。出典の URL が一致するカードが一枚ある | そのカードに結び付け、内容を書く | 配送済み | `published` に 1 | 不要 |
| 作成の結果が不明 | 次の同期。一致するカードが無いか、二枚以上ある | 送らない | 変更なし | `held` に 1 | 人が Notion を確かめ、[`notion-sync.delivery.retry`](#notion-syncdeliveryretry) |
| 作成の結果が不明 | 人が「作られていない」と確かめて解除する | 印を戻す | 未配送 | `{ "ok": true }` | 次の同期が作る |
| 配送済み | 同期。元の内容が変わった | 今のカードの管理部分だけを直す | 配送済み | `published` に 1 | 不要 |
| 未配送、配送済み | 同期。カードが消された、別のチームかボードへ移された | 送らない | 変更なし | `held` に 1。`uncertain` の一覧には出ない | Notion でカードを戻す |

| 入力・状況 | 期待結果 |
|---|---|
| 変わったカードも配送も無く、Notion がすぐ答える | 1 秒以内に `succeeded`。件数はすべて 0 |
| 取り込むカードが 20 枚あり、30 秒かかる | 1 秒で `pending`。`import`、`dispositions`、`specs`、`sprints` の順に push で届き、根が `succeeded` になる |
| `specs` の途中で 429 | `specs` は `rate-limited` で `failed`、`sprints` は `skipped`、根は `failed`。取り込んだ断片と、公開したカードは残る |
| 仕様の一枚だけが 400 で断られる | 残りは公開され、根は `succeeded`。`rejectedStatus` は 400 |
| カードの作成の応答が切れる | `outcome-uncertain`。次の同期は出典の URL で探し、二枚目を作らない |
| 同じ project で二つ目を出す | `CHAIN_BUSY`。一つ目は続く |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/notion-sync/run`。本文は読まない (4 KiB まで)。すべて終わるまで答えず、200 `{ imported, published, reported, held, rejectedStatus }` を返す |
| 今のエラー | 409 `notion_board_unconfigured`、`notion_token_unconfigured`、`notion_sync_busy`、429 `notion_rate_limited` (`detail.retryAt` と `retry-after`)、502 `notion_rejected` (`detail.status`)、`notion_outcome_uncertain`、500 `notion_sync_failed` |
| 今の相手 | 画面 (`web/src/lib/notion-sync-api.ts`) |
| 変わること | 1 秒で応答が返る。途中の件数が見える。全体の期限ができる。一枚の配送の失敗で全体の結果が消えない |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## notion-sync.delivery.retry

| 項目 | 内容 |
|---|---|
| 目的 | 人が「Notion に作られていない」と確かめた配送を、次の同期で作り直せるようにする |
| 口 | `POST …/notion-sync/retry-confirmed-absent` |
| 認可 | `owner`、`planner` |
| 副作用 | 配送を一つ「未配送」へ戻す。Notion は呼ばない |
| 使う相手 | 見つからなかった (画面は対象を表示するだけで、この口を呼ばない) |
| 要求の大きさ | 4 KiB |
| 同時に進める数 | [`notion-sync.settings.replace`](#notion-syncsettingsreplace) と同じ枠 |

Notion の応答を待たないので `単発` とする。

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `kind` | 文字列 | 必須 | `spec`、`sprint`、`disposition` |
| `entityId` | 文字列 | 必須 | 1〜200 字。`uncertain` の一覧の値 |
| `confirmedAbsent` | 真偽 | 必須 | `true` だけ |

知らない項目は拒否する。応答は `{ "ok": true }`。**確かめずに呼ぶと、同じカードが二枚できる。**

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `notion_absence_confirmation_required` | 要求の形が違う、`confirmedAbsent` が `true` でない | 不可 | 要求を直す |
| 404 | `notion_delivery_not_held` | 結果が不明の配送ではない | 不可 | 一覧を読み直す |
| 409 | `notion_board_unconfigured` | 設定が無い | 不可 | 設定する |
| 409 | `notion_sync_busy` | 同期が進んでいる | 可 | 終わるのを待つ |
| 409 | `spec_version_conflict` | 一度は配送した物、またはカードの ID が分かっている物 | 不可 | 次の同期に任せる |

| 入力・状況 | 期待結果 |
|---|---|
| 結果が不明の仕様を解除し、同期する | カードが一枚できる |
| 同じ要求を二度送る | 二度目は 404 `notion_delivery_not_held` |

## Concordia への道

依頼を出す道と状態を読む道は 2 つあり、設定で選ぶ。口の path と応答の形はどちらでも同じ。

| | HTTP (既定) | サービス間の接続 |
|---|---|---|
| 使う条件 | `PRAEFORMA_CC_URL` か `CONCORDIA_URL` | `PRAEFORMA_SERVICE_LINK_CONCORDIA=1` ([設定](service-link.md#待受))。両方あれば、こちらを使う |
| 依頼を出す | `POST /v1/delegation/invoke` | 操作 `delegation.submit` (`0x0c01`) |
| 状態を読む | `GET /v1/delegation/runs/{id}` を 1 件ずつ | 操作 `delegation.read` (`0x0c03`) を 50 件ずつ |
| テンプレート | `PRAEFORMA_CC_TEMPLATE` が要る | 使わない。`template` は null |
| 依頼文の上限 | 20000 字 | 7000 字 |
| AI が動く時 | 出してすぐ | Concordia の持ち主が、カードで承認した後 |

サービス間の接続では、次のとおり動く。

- **番号:** `requestKey` は `cc-link:<依頼の記録の番号>`。答えが届かなければ、同じ要求を 3 回まで送る。何度届いても委託は一つになる。
  送り終えた後に `POST …/cc/send` をもう一度呼ぶと、別の依頼になる。
- **送る前の記録:** 依頼の記録と[送る中身](../schema/cc-submissions.md)を先に書いてから送る。番号を受け取るまで、`ccId` には `requestKey` が入る。
  受け取る前に落ちたか、答えが届かなかった依頼は、頼んでから 1 分より後の取り込み (30 秒ごとか `delegation.sync`) が、同じ `requestKey` と同じ中身で送り直す。
  24 時間たっても番号が分からなければ `failed` にする。
- **もう一度押したとき:** 番号の分からない依頼が残っている間に、同じ対象へ同じ中身を頼むと、その依頼を送り直す。委託は増えない。
- **project:** Concordia の登録を、project の名前、次に `anatomiaRepo` のリポジトリの名前 (`owner/repo` の後ろ) で探す。
- **長い依頼文:** 7000 字を超えたら、個人用モードでは対象の節を行の切れ目で切り、続きが全体の仕様書にあると書く。
  頭と補足だけで超えるなら断る。複数人モードでは全体の仕様書を読むのにログインが要るので、切らずに 400 `cc_prompt_too_long` で断る。
- **切り替え:** HTTP で出した依頼は Concordia が `missing` で答えるので、HTTP の設定が残っていれば、そちらで読む。
  無ければ、前の状態のまま残る。

| 接続だけの固有のエラー | HTTP | 条件 | 復旧 |
|---|---|---|---|
| `cc_project_unregistered` (`detail.projects`) | 400 | どちらの名前も Concordia の登録に無い | Concordia に登録する |
| `cc_busy` (`detail.reason`) | 503 | Concordia が混んでいるか、承認待ちが多い | 時間を置いて送り直す |
| `cc_failed` (`detail.code`、`detail.reason`) | 502 | そのほかの理由で断られた。`code` は Concordia の error の番号 | 設定と Cernere の登録を確かめる |

`cc_unreachable` (`detail.reason`) と `cc_bad_payload` は HTTP と同じ意味で使う。`cc_unreachable` のときは、委託ができていることもあるので、記録を残して後から送り直す。
ほかのエラーでは、作られていないと分かっていれば記録も残さない。

## delegation.list

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、Concordia に繋がっているかと、出した依頼の状態を読む |
| 口 | `GET …/cc/status` |
| 認可 | 全役割 |
| 副作用 | なし。Concordia は呼ばない |
| 使う相手 | `browser` |

応答は `{ configured, template, links }`。`links` は新しい順の全件で、上限もページも無い。

- 行は `id, projectId, targetKind, targetId, ccKind ("delegation_run"), ccId, status, lastSyncedAt, createdAt, updatedAt`。
- `configured` は、[どちらかの道](#concordia-への道)の設定があるかどうかで、相手が動いているかは示さない。
- `template` は `PRAEFORMA_CC_TEMPLATE` の値か null。サービス間の接続ではいつも null。

固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 接続先が設定されていない | `configured` は偽。`links` は前の記録のまま |

## delegation.create

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、確かめた仕様、画面、遷移の一つを、Concordia に実装の仕事として出す |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | あり。Concordia に委託を一つ作る (子の AI セッションが動く)。Praeforma に依頼の記録と監査を残す |
| 使う相手 | `browser` (遷移図と、画面の編集) |
| `waitMs` | 1000 |
| `timeoutMs` | 50000。`after` でつながる単位の上限 (5 + 30 + 5 秒) に、終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `true`。`delegate` の途中で再起動したら、同じ番号で相手に聞き直してから終える |
| `cancel` | `none`。相手が委託を作ったかどうかを、こちらから取り消せない |
| 同時に進める数 | project ごとに 1。超えたら `CHAIN_BUSY` (今は上限が無い) |

委託した仕事の完了は待たない。何時間もかかるので、[`delegation.sync`](#delegationsync) で状態を取り込む。

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `targetKind` | 文字列 | 必須 | `spec`、`layout`、`transition` |
| `target` | 文字列 | 必須 | 1 字以上。`layout` と `transition` は ID、**`spec` は仕様の番号 (`code`)** |
| `note` | 文字列 | 任意 | 4000 字まで |
| `requestKey` | UUID | 必須 | 送る側が付ける、依頼の番号。同じ依頼を出し直すときは、`chain` を新しくしても同じ値を入れる |

テンプレートの名前は要求から受けない。サーバーの設定だけで決まる。

### チェーンの形

```text
delegation-create
├─ prepare                     対象の節を切り出して、依頼文を作る
├─ delegate   after prepare    Concordia に委託を作る (呼び出し。下は Concordia が足す)
└─ record     after delegate   依頼を記録する
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `prepare` | - | 必須 | `title:文字列, anatomiaDomain:文字列, promptLength:整数` | `cc-unconfigured`、`cc-template-unset`、`target-not-found`、`anatomia-domain-unset`、`prompt-too-large` (すべて再試行不可) | 自分 | DB の読み取り。上限 5 秒 |
| `delegate` | `prepare` | 必須 | `run:文字列, status:文字列, queuePosition:整数か null` | `cc-unreachable` (再試行可、副作用は `unknown`)、`cc-failed` (再試行不可)、`cc-bad-output` (再試行不可、副作用は `unknown`)、`refused` | `Cc` の `delegation.submit` | 計っていない。上限 30 秒 |
| `record` | `delegate` | 必須 | `link:Id` | `record-failed` (再試行可)。相手の委託は残る | 自分 | DB の書き込み。上限 5 秒 |

- 深さは自分の分で 2。相手に渡す `unitLimit` は 16 とし、単位の数は最大 19 (根 1、`prepare` と `record` で 2、相手の分 16)。
- `delegate` には、`requestKey` から作る番号 (Concordia の `request_key`、200 字まで) を必ず付ける。
  応答を失い、新しい `chain` で出し直しても、委託は一つになる。
- `delegate` を待つ間は、DB の接続を持たない。

### 応答とエラー

`data` は `{ link:Id, run:文字列, status:"queued" }`。`status` は記録の状態で、委託の進み具合は `delegation.sync` で変わる。
要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) を使う。根の失敗は `child-failed`。

### 状態と受け入れケース

記録の状態は 4 つで、Concordia の状態を畳む。

| 記録の状態 | HTTP で読む Concordia の状態 | サービス間の接続で読む `state` |
|---|---|---|
| `queued` | `queued`、`pending`、知らない値、値が無い | `awaiting-approval`、`queued`、終わっていない知らない値 |
| `running` | `launching`、`spawned`、`running`、`blocked` | `running`、`unknown` |
| `done` | `completed` | `done` |
| `failed` | `failed`、`spawn_failed` | `final` が真で、`done` でない物すべて |

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| (無し) | `delegation.create`。相手が委託を作った | 記録と監査を書く | `queued` | 記録の番号 | 同じ要求は今の封筒 |
| `queued`、`running` | 30 秒ごとの取り込みか `delegation.sync` | 相手の状態を読み、上の表で書く | 上の表 | 読んだ数 | 可 |
| `queued`、`running` | 取り込み。相手が答えない、委託が無い | 無し (記録に残し、次へ進む) | 変更なし | 数に入れない | 次の取り込み |
| `done`、`failed` | 取り込み | 読まない | 変更なし | - | 不要 |

`blocked` は「人の返事待ち」だが、記録では `running` に見える。

| 入力・状況 | 期待結果 |
|---|---|
| Concordia が 0.2 秒で委託を作る | 1 秒以内に `succeeded`。記録が一つ |
| Concordia が受け付けた直後に Praeforma が落ちる | 起動し直した後の取り込みで番号が入る。委託も記録も一つ |
| 委託の作成に 5 秒かかる | 1 秒で `pending`。`prepare` の結果が入っている。`delegate`、`record` の順に push で届き、根が `succeeded` になる |
| 画面にドメインが付いていない | `prepare` は `anatomia-domain-unset` で `failed`、残りは `skipped`。委託は作られない |
| `delegate` が 30 秒で終わらない | `failed` (`upstream-timed-out`) で、副作用は `unknown`。新しい `chain` と同じ `requestKey` で出し直すと、できていた委託を受け取る |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/cc/send`。本文は `{ target_kind, target_id, note? }` (知らない項目は捨てる)。相手が答えるまで最長 30 秒待ち、201 `{ link, prompt_file_path }` を返す |
| 今のエラー | 400 `bad_body`、`anatomia_domain_required`、`cc_template_required`、`cc_prompt_too_long`、404 `project_not_found`、`target_not_found`、502 `cc_unreachable` (`detail.reason`)、`cc_failed` (`detail.status`、`detail.body`)、`cc_bad_payload`、503 `cc_unconfigured`。サービス間の接続では[固有のエラー](#concordia-への道)が加わる |
| 今の相手 | 画面 (`web/src/components/flow/CcPanel.tsx`、`web/src/components/scene-editor/RegionAdjustment.tsx`)。どちらも `layout` と `transition` だけを送る |
| 今の依頼文 | 対象の節と、全体の仕様書を読む URL (`GET …/export/spec.md`)。合わせて 20000 字まで (Concordia の `extra_prompt` の上限。サービス間の接続では[上の決まり](#concordia-への道)) で、超えたら送らずに 400 `cc_prompt_too_long` (`detail.length`、`detail.max`) を返す |
| 変わること | 1 秒で最初の応答が返る。出し直しても委託が増えない |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す |

## delegation.sync

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、まだ終わっていない依頼の状態を、30 秒ごとの取り込みを待たずに Concordia から読み直す |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project のメンバーの利用者の証明 |
| 副作用 | あり。依頼の記録の状態と、読んだ時刻を書く |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 75000。`after` でつながる単位の上限 (5 + 60 秒) に、終わりの記録の 10 秒を足した。今は全体の上限が無い |
| `retainMs` | 3600000 |
| `durable` | `true`。途中の再起動では `failed` (`interrupted`) で終え、次の取り込みに任せる |
| `cancel` | `cooperative`。待っている相手への要求を打ち切る |
| 同時に進める数 | project ごとに 1。超えたら `CHAIN_BUSY` (今は上限が無く、定期の取り込みとも重なる) |

### 要求

要求は `project` (Id、必須) だけ。

### チェーンの形

```text
delegation-sync
├─ links                                       終わっていない依頼を選ぶ
└─ runs × まとまり (10 件ずつ、上限 10、並列)  after links    Concordia の状態を読んで書く
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `links` | - | 必須 | `open:整数, omitted:整数` | `cc-unconfigured` (再試行不可) | 自分 | DB の読み取り。上限 5 秒 |
| `runs`。`key` は `b1`〜`b10` | `links` | 任意 | `updated:{ link:Id, status:文字列 }[], failed:Id[]` | `cc-unreachable` (再試行可)。まとまりの全件が読めないときだけ失敗とする | `Cc` の `delegation.read` | 計っていない。1 件 5 秒、まとまりで上限 60 秒 |

- 深さは 2、単位の数は最大 12。依頼を一件ずつ単位にしない。
- 前に読んだ時刻の古い物から 100 件までを読む。残りは `omitted` に数え、次の回に読む。
- 相手を待つ間は、DB の接続を持たない。

### 応答とエラー

`data` は `{ updated:整数, failed:整数, omitted:整数 }`。一覧は [`delegation.list`](#delegationlist) で読む。
要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) を使う。

### 状態と受け入れケース

固有の状態は [依頼の記録](#delegationcreate) にある。

| 入力・状況 | 期待結果 |
|---|---|
| 終わっていない依頼が無い | 1 秒以内に `succeeded`。`runs` の単位は無い |
| 依頼が 20 件あり、相手が 1 件に 1 秒かかる | 1 秒で `pending`。まとまりごとに push が届き、根が `succeeded` になる |
| 片方のまとまりの間だけ、相手が止まる | そのまとまりが `failed`。もう片方の結果は残り、根は `succeeded` |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/cc/sync`。本文は読まない。終わっていない依頼を 1 件ずつ、それぞれ最長 30 秒待って読み、200 `{ updated, links }` を返す。読めなかった依頼は応答に出ない |
| 今のエラー | 503 `cc_unconfigured` |
| 今の相手 | 画面 (`web/src/components/flow/CcPanel.tsx`)。別に、サーバーが 30 秒ごとに全 project の分を同じ処理で読む |
| 変わること | 期限ができる。読めなかった数が分かる。依頼文の全文を含む `GET /v1/delegation/runs/{id}` をやめ、状態だけの口を使う |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。Concordia が状態の変化を push で送るようになれば、30 秒ごとの取り込みも要らなくなる |

## branch-snapshot.read

| 項目 | 内容 |
|---|---|
| 目的 | 作業中のセッションが、今の設計データの写し一式を受け取り、ブランチの `.praeforma/` に書く |
| 口 | `GET …/branch-snapshot` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `cli` (`praeforma-native snapshot` と、Node 版の `server/scripts/pf-snapshot.ts`)。待ちは 30 秒 |

git は使わず、DB の読み取りだけで作るので `単発` とする。応答は `{ files: { path, content }[] }`。`files` はいつも
`.praeforma/manifest.json`、`model.json`、`spec.md`、`flow.mmd` の 4 つで、この順に並ぶ。
中身は [写しの形](../feature/branch-snapshot.md#写しの形) に従い、同じデータなら同じ文字列になる。

project の全体を一つの応答に入れ、大きさの上限は無い (CLI は 256 MiB まで読む)。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 続けて二度読む | 二度とも同じ内容 |
| 利用者を特定する項目 (`…By`、`…UserId`、`…DisplayName`) がある | `model.json` に出ない |

## branch-snapshot.branch.list

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、各ブランチに置いた写しと、今の設計データとの違いを見る |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project のメンバーの利用者の証明 |
| 副作用 | なし。git は読み取りの命令だけを使う |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 105000。`after` でつながる単位の上限 (5 + 30 + 60 秒) に、終わりの記録の 10 秒を足した。今は全体の上限が無い |
| `retainMs` | 3600000 |
| `durable` | `false`。副作用が無いので、新しい `chain` でやり直してよい |
| `cancel` | `cooperative`。git の子プロセスを止める |
| 同時に進める数 | project ごとに 1、サービス全体で 4。超えたら `CHAIN_BUSY` (今は上限が無い) |

### 要求

要求は `project` (Id、必須) だけ。

### チェーンの形

```text
branch-snapshot
├─ current                                          今の写しを作り、リポジトリのフォルダを決める
├─ branches  after current                          ブランチを新しい順に 50 件まで並べる (git)
└─ compare × まとまり (10 本ずつ、上限 5、並列)  after branches    写しを読んで比べる (git)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `current` | - | 必須 | `repoDir:文字列, specVersion:文字列` | `repo-dir-not-found` (再試行不可) | 自分 | DB の読み取りと、フォルダの一覧。上限 5 秒 |
| `branches` | `current` | 必須 | `items:{ name, commit, updatedAt }[] (50 件まで)` | `git-failed` (再試行可) | 自分 (`git` の子プロセス) | 計っていない。上限 30 秒 |
| `compare`。`key` は `b1`〜`b5` | `branches` | 任意 | `items:{ name, state, branchSpecVersion, files }[]` | `git-failed` (再試行可) | 自分 (`git` の子プロセス) | 計っていない。上限 60 秒 |

`compare` の `state` は `none` (写しが無い)、`invalid` (manifest が読めない)、`same`、`differs`。`files` は
`{ path, status }[]` で、`status` は `same`、`changed`、`missing_in_branch`、`only_in_branch`。

- 深さは 2、単位の数は最大 8。ブランチの一覧が決まった時点で `compare` を足す。
- 一つの `compare` は、`git cat-file --batch` のような一度の起動でまとめて読む。今のようにファイルごとに起動すると、60 秒に収まらないことがある。
- 一つのまとまりが失敗しても、残りは続ける。
- git を待つ間は、DB の接続を持たない。

### 応答とエラー

`data` は `{ repoDir:文字列, branches:整数, failed:整数 }`。ブランチごとの結果は `trace` で受け取る。要求の拒否は
[チェーンの共通の code](api/README.md#チェーンの-api) を使う。

### 状態と受け入れケース

固有の状態は無い。

| 入力・状況 | 期待結果 |
|---|---|
| ブランチが 1 本で、写しがある | 1 秒以内に `succeeded`。`compare` は一つ |
| ブランチが 50 本あり、5 秒かかる | 1 秒で `pending`。`branches`、`compare` × 5 の順に push で届き、根が `succeeded` になる |
| 一つのまとまりの git が失敗する | その `compare` だけが `failed`。`failed` は 1、残りは届く |
| リポジトリのフォルダが見つからない | `current` は `repo-dir-not-found`、残りは `skipped`、根は `failed` |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `GET …/branch-snapshot/branches`。すべて終わるまで答えず、200 `{ repoDir, items: { name, commit, updatedAt, state, branchSpecVersion, files }[] }` を返す |
| 今のエラー | 409 `repo_dir_not_found`、500 `git_failed:for-each-ref`、`git_failed:ls-tree` (**一本でも読めなければ全体が失敗する**) |
| 今の相手 | 画面 (`web/src/components/BranchSnapshotPanel.tsx`) |
| 今の動き | git を一つずつ順に起動する。1 回の上限は 30 秒と 64 MiB。最大で 1 + 50 × (1 + 64) = 3251 回になる |
| 変わること | ブランチの名前が先に見える。まとまりの失敗が全体の失敗にならない。期限ができる |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す |

## branch-snapshot.binding.replace

| 項目 | 内容 |
|---|---|
| 目的 | project の写しを読むリポジトリのフォルダを決める |
| 口 | `PUT …/branch-snapshot/binding` |
| 認可 | `owner` |
| 副作用 | project にフォルダの名前を書く |
| 使う相手 | 見つからなかった (画面は「設定してください」と案内するだけで、この口を呼ばない) |

要求は `repoDir` (文字列、必須、前後の空白を除いて 1〜255 字) だけ。知らない項目は拒否する。リポジトリの置き場
(`PRAEFORMA_GIT_REPOS_ROOT`、無ければ Praeforma のリポジトリの親) の直下にあり、`.git` を持つフォルダの名前に限る。大文字と小文字は区別しない。
応答は `{ repoDir }`。

設定が無い project は、project の名前、次に Anatomia の repo の名前と同じフォルダを使う。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_binding` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `repo_dir_not_found` | 置き場に無い | 不可 | 名前を直す |

| 入力・状況 | 期待結果 |
|---|---|
| 置き場にあるフォルダの名前を、大文字で送る | 200。実際のフォルダの名前を返す |
| `../other` を送る | 400 `repo_dir_not_found`。何も変わらない |

## 外へ送る知らせ

仕様、シーン、ドメインの保存が成功すると、Praeforma は Concordia へ変更の知らせを一つ送る。要求への応答ではなく、
どの API の応答も待たせない。どの保存がどの `kind` になるかは
[cc-management-events.md](../feature/cc-management-events.md#通知する保存) にある。

### 送り先

| 項目 | 内容 |
|---|---|
| 口 | Concordia の `POST /v1/management/events` (`CC-MGMT-02`)。相手の受け口は `src/api/management.ts` と `src/management/service.ts` の `ingestEvent` |
| 設定 | `CONCORDIA_MANAGEMENT_EVENTS_URL` をそのまま使う。空なら `CONCORDIA_URL` の origin に上の path を付ける。どちらも無いか `off` なら送らない |
| 許す宛先 | `https`、または loopback への `http`。URL に認証、クエリ、`#` があれば拒む。**拒んだときは警告を一度出して、送らないまま動き続ける** |
| 認証 | 付けない。相手も、同じ PC からの要求を信じるだけである |
| 転送 | 追わない |
| 待ち | 1 件 5 秒。応答は状態の番号だけを見て、本文は読まない |

### 形

| 項目 | Praeforma が送る値 | Concordia が受ける値 |
|---|---|---|
| `event_key` | `pf:<対象>:<SHA-256 の 64 桁>` | 200 字まで。英数字で始まり、`._:/#-` を使える |
| `source` | `pf` | 英小文字で始まる 32 字まで。`cc` は拒む |
| `kind` | `<対象>-<操作>`。対象は `spec`、`scene`、`domain`、操作は `created`、`updated`、`deleted` | 英小文字で始まる 2〜41 字 |
| `project_code` | project の ID。形が合わなければ `pf-` と 32 桁 | 64 字まで。任務の `project_codes` に同じ値が無ければ、受け取っても配られない |
| `target_key` | `<対象>/<ID>`。形が合わなければ `<対象>/<64 桁>` | `event_key` と同じ形。省ける |
| `origin` | `human`、`ai` | `human`、`ai`、`system` |
| `summary` | 操作ごとの定型文。利用者の文章は入れない | 2000 字まで |
| `observed_at` | 保存した時刻 (Unix ミリ秒) | 0 以上の整数。省けば受けた時刻 |

今の両方のコードで、形は合っている。Concordia の仕様の表は `spec-changed` と `pf:spec-changed:<id>:<change-id>` を
例にしているが、受け口は値を決め打ちしていないので、違っていても受け取る。

### 相手の答えと扱い

| 相手の答え | 意味 | Praeforma の扱い |
|---|---|---|
| 201 | 新しく保存した | 終わり |
| 200 | 同じ `event_key` と内容を、もう持っている | 終わり |
| 400 `invalid_input`、`invalid_body`、`reserved_source` | 形が違う | 捨てて、警告を出す |
| 409 `event_key_conflict` | 同じ `event_key` で内容が違う | 捨てて、警告を出す |
| ほかの 4xx (404、408、429 も) | 口が無い、混んでいる | 捨てて、警告を出す |
| 3xx、5xx、5 秒で終わらない、届かない | 受け取ったか分からない | 同じ内容で出し直す |

出し直しは 5 秒後から始め、倍に延ばし、5 分で止める。回数の上限は無い。相手は `event_key` で一つにまとめるので、二度届いても増えない。

### 待ち行列

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| (無し) | 保存の成功。行列が 1000 件より少ない | 行列に積む | 待ち | 保存の応答は変わらない | 同じ `event_key` は積まない |
| (無し) | 保存の成功。行列が 1000 件 | 積まずに警告を出す | (無し) | 保存の応答は変わらない | **知らせは失われる** |
| 待ち | 送る時刻が来た。ほかを送っていない | 1 件だけ送る | 送信中 | - | - |
| 送信中 | 2xx、4xx | 行列から外す | (無し) | 4xx は警告 | しない |
| 送信中 | それ以外 | 次に送る時刻を決める | 待ち | - | 自動 |
| 待ち、送信中 | Praeforma の停止、異常終了 | 打ち切って捨てる | (無し) | - | **知らせは失われる** |

行列はメモリの中だけにある。後から送り直す口も、Concordia が抜けに気づく仕組みも無い。確かな記録が要る相手は、
Praeforma の API を読む。

| 入力・状況 | 期待結果 |
|---|---|
| Concordia が止まっている間に仕様を直す | 保存はすぐ成功する。Concordia が戻ると、次の出し直し (長くて 5 分後) から順に届く |
| 相手が保存した後、応答が切れる | 同じ内容をもう一度送り、相手は 200 を返す。変更の列には一件だけ |
