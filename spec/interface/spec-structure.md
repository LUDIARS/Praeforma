---
title: 断片・スプリント・体系の組み立ての API
type: interface
service: praeforma
domain: spec-authoring
status: current
---

# 断片・スプリント・体系の組み立ての API

断片を集め、LLM に体系の案を作らせ、人が確定するまでの API を定める。機能の要件は
[spec-reconstruction.md](../feature/spec-reconstruction.md)、[fragment-sprints.md](../feature/fragment-sprints.md)、
[fragment-cleanup-todo.md](../feature/fragment-cleanup-todo.md)、[scene-map.md](../feature/scene-map.md) にある。

各節に書いていない項目とエラーは [共通の決まり](api/README.md) に従う。口の `…` は `/api/projects/{pid}` を指す。
実装は `native/src/pf/routes/fragment_core.cpp`。体系の組み立ての段は `native/src/pf/areas/a11_structure/stages.cpp` にあり、
今の口 `POST …/spec-versions/reconstructions` もその段を呼ぶ。
段を一つのチェーンとして動かす部品は同じフォルダの `compose.cpp`。口にはまだ載せていない。

**体系は案であり、人が確定するまで仕様は変わらない。** 案を作る API は、案を保存して終わる。仕様を書き換えるのは
[`spec.proposal.confirm`](#specproposalconfirm) と [`spec.proposal.decide`](#specproposaldecide) だけで、どちらも人の操作で呼ぶ。

この領域で繰り返し使う形:

- 断片: `id, projectId, content, source ("pf" か "cc"), sourceEventId, createdBy, createdAt, implementationState, implementationEvidence, implementationUpdatedBy, implementationUpdatedAt, revision`
- スプリント: `id, projectId, title, goal, createdBy, createdAt, counts { total, implemented, unimplemented, unverified, reconstructed, pendingNotImplemented }, stage ("empty"、"checking"、"ready"、"structured")`
- 案: `id, material { head, specs[], fragments[], domains[], sprintId? }, plan { changes[], deferred[], rejected[]? }, confirmedVersion, fragmentScope?`

## spec.structure.compose

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面と Concordia が、未処理の断片から体系の案を作り、その案が触れるシーンの地図と詳細までを、出来た所から受け取る |
| 口 | サービス間 transport の [`0x0608`](service-link.md#体系の組み立て) (C++ 版だけ。既定は切)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | あり。確定前の案を一つ保存する (`spec_reconstructions`)。仕様、断片、版は変えない |
| 使う相手 | `browser`、`Cc` (Concordia の仕様の下書きと、Gen5 の仕様の同期) |
| `waitMs` | 1000 |
| `timeoutMs` | 450000。`after` でつながる単位の上限 (5 + 5 + 125 + 5 秒) に、並列の子の遅い方 (300 秒) と、終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `true`。案を保存する副作用がある。再起動で LLM の子プロセスは失われるので、途中の `structure` は `failed` (`interrupted`) で終える |
| `cancel` | `cooperative`。`structure` では LLM の子プロセスを止める |
| 同時に進める数 | project ごとに 1。サービス全体で 4 (今の口も同じ。LLM を使う口の全部で数え、超えると 429 `llm_busy`)。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `sprint` | Id | 任意 | その project のスプリント。省くと、未処理の断片のすべて |
| `scenes` | Id の配列 | 任意 | 0〜32 件。詳細を返すシーン。省くと、案が触れるシーンを先に、残りを地図の並び (最初のシーン、名前順) で 32 件まで。`[]` なら詳細を返さない |

### チェーンの形

```text
spec-structure
├─ spec-check                            仕様を確認
├─ fragments      after spec-check       フラグメントを返す
├─ structure      after fragments        体系の案を返す (LLM。確定はしない)
└─ scene-graph    after structure        シーンの地図を返す
   ├─ code-scenes                        Anatomia のシーングラフ (呼び出し。下は Anatomia が足す)
   └─ scene-detail × シーンの数 (上限 32、並列)   シーンの詳細を返す
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `spec-check` | - | 必須 | `head:{ major, minor, patch, revision }, specs:整数, domains:整数` | `domain-required` (再試行不可。ドメインが一つも無い)、`material-too-large` (再試行不可。仕様が 500 件を超える) | 自分 | DB の読み取り。上限 5 秒 |
| `fragments` | `spec-check` | 必須 | `total:整数, items:{ id:Id, revision:整数, excerpt:文字列 (100 字まで) }[] (500 件まで)` | `no-pending-fragments` (再試行不可)、`material-too-large` (再試行不可。断片が 500 件を超える、または資料が 180,000 字を超える) | 自分 | DB の読み取り。上限 5 秒 |
| `structure` | `fragments` | 必須 | `proposal:Id, changes:{ index:整数, spec:Id か null, domain:Id, title:文字列, fragments:整数 }[] (100 件まで), deferred:整数, rejected:整数` | [LLM の共通の理由](api/README.md#チェーンの-api)。案が断片を漏らす、二度使う、無い対象を指すときは `llm-bad-output`。残る副作用は `none` | 自分 (`claude` の子プロセス) | 計っていない。上限 120 秒 + 後始末 5 秒 |
| `scene-graph` | `structure` | 必須 | 下の表 | なし | 自分 | DB の読み取り。自分の分の上限 5 秒 |
| `code-scenes` | - | 任意 | 下の表 | [Anatomia の共通の理由](api/README.md#チェーンの-api) | `An` の `scene.graph.read` (`detail` は `false`) | 計っていない。上限 300 秒 (内容が変わっていると解析が走る) |
| `scene-detail`。`key` は layout の Id | - | 任意 | 下の表 | `scene-not-found` (再試行不可。途中で消された) | 自分 | DB の読み取り。上限 15 秒 |

`scene-graph` の `result`:

| 項目 | 型 | 内容 |
|---|---|---|
| `scenes` | `{ id, name, kind, isDefault, specs:整数, touchedBy:整数[], codeScene:文字列か null, hasCapture:真偽 }[]` | シーンの節。`touchedBy` は、そのシーンに置いた仕様を書き換える `changes` の `index` |
| `edges` | `{ from:Id, to:Id, count:整数 }[]` | 遷移。同じ二つのシーンの間は一つにまとめる |
| `unplaced` | 整数[] | どのシーンにも置かれていない `changes` の `index`。新しい仕様は必ずここに入る |
| `omitted` | Id[] | 詳細を返さないシーン |
| `code` | `requested`、`unconfigured`、`repo-unset`、`too-deep` のどれか。Anatomia に頼んだかどうか | `requested` のときだけ `code-scenes` の単位を足す |

`code-scenes` は Anatomia の `scene.graph.read` を、詳細なし (`detail` は `false`) で呼ぶ。シーンごとの詳細は Praeforma の
`scene-detail` が返すので、Anatomia には作らせない。`result` は相手の `data` から次を写し、シーンの一覧は、相手が下に足す
`graph` の `result` として届く。`scenes` の `codeScene` と `graph` の `id` で照らし合わせる。

| 単位 | 写す項目 | 型 |
|---|---|---|
| `code-scenes` | `basis`、`total`、`next` | `canonical` (保存済みの正本) か `derived` (今のコードから導いた物)、整数、文字列か null (500 件を超えるときの続き) |
| その下の `graph` | `scenes` | `{ id, label, kind, origin, description, anchor }[]` (500 件まで) |
| 同じ | `edges` | `{ from, to, kind ("contains"、"transitions") }[]` (2000 件まで) |

`scene-detail` の `result`:

| 項目 | 型 | 内容 |
|---|---|---|
| `name`、`kind`、`description` | 文字列 | シーンの基本 |
| `specs` | `{ id, code, title, via }[]` | 置いた仕様。`via` は `scene` (直付け) か `actor` (配置した物を通す) |
| `changes` | 整数[] | このシーンに触れる `changes` の `index` |
| `parts` | `{ id, label, shape, spec }[]` | 仕様が求める部品 (今の `required-parts` と同じ) |
| `outgoing` / `incoming` | `{ to:Id, trigger, label }[]` / 整数 | 出ていく遷移と、入ってくる数 |
| `editor` | `{ revision:整数, frames:整数, elements:整数, hasCapture:真偽 }` | 画面の編集を開くための番号と大きさ。配置の本体と画像は入れず、[`scene.document.read`](scenes.md#scenedocumentread) で読む |

- 深さは自分の分で 3。Anatomia が下に 2 段を足すので、全体で 5 (渡された `call` の深さが 1 のとき)。単位の数は最大 45
  (根 1、段 4、`code-scenes` とその下で 8、詳細 32)。Anatomia に渡す `unitLimit` は、`code-scenes` 自身を含めて 8 とする。
- 必ず作る単位は、根から 2 段で 5 つ。渡された `call` の深さが 7 を超えるか、`unitLimit` が 5 より小さければ
  `CHAIN_LIMIT_EXCEEDED` で拒否する。`unitLimit` が 45 に足りなければ、先に詳細の数を減らし、それでも足りなければ
  `code-scenes` を足さない。
- Anatomia の下に 2 段取れない深さ (渡された `call` の深さが 5 以上) で呼ばれたら、`code-scenes` を足さず、`code` を `too-deep` にする。
- 失敗しても、並列の単位は止めない。`code-scenes` と `scene-detail` の失敗は、根を失敗にしない。
- `structure` の結果は、確定前の案である。呼び出し元は表示と確認にだけ使い、仕様として扱わない。`scene-graph` と
  `scene-detail` も、今の仕様と、案が触れる場所を重ねて見せるだけで、案を当てた後の姿ではない。
- `structure` が成功した後の失敗、取消、期限切れでは、保存した案が残る。根の `effect` は `committed` とする。
- LLM を待つ間と Anatomia を待つ間は、DB の接続を持たない。

順番と形を選んだ理由:

- `scene-graph` は、案の `changes` が触れるシーンに印を付けるので、`structure` を待つ。
- Anatomia の答えを待たずに、地図と詳細を返す。Praeforma のシーンは Anatomia のシーンの ID を既に持っているので、
  後から届いても照らし合わせられる。解析に数分かかる repo でも、ほかの結果は先に見える。
- 詳細が 32 件を超えるときは失敗にせず、`omitted` に入れる。呼び出し元は `scenes` を指定して、続きを出し直せる。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。途中の結果は `trace` で受け取る。

| 項目 | 型 | 内容 |
|---|---|---|
| `proposal` | Id | 保存した案。[`spec.proposal.read`](#specproposalread) で全文を読む |
| `changes` / `deferred` / `rejected` | 整数 | 案の中の件数 |
| `scenes` / `failedScenes` | 整数 / Id[] | 詳細を返せたシーンの数と、返せなかったシーン |
| `code` | 文字列 | `scene-graph` の `code`。`code-scenes` が失敗したら `failed` |

要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) と、チェーンの仕様の code を使う。スプリントが無ければ
`PF_NOT_FOUND`。根の失敗は `child-failed` で、どの単位が失敗したかは `trace` で分かる。

### 状態と受け入れケース

固有の状態は、案の確定だけで、チェーンの外にある ([状態](#案の状態))。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| `structure` の代役が 0.1 秒で答え、全体が 1 秒以内に終わる | `succeeded` の応答一つ。push は無い |
| LLM に 30 秒かかり、シーンが 5 つある | 1 秒で `pending`。`spec-check` と `fragments` の結果が入っている。体系の案、シーンの地図、5 つの詳細の順に push で届き、根が `succeeded` になる |
| 未処理の断片が無い | `fragments` は `no-pending-fragments` で `failed`、`structure` と `scene-graph` は `skipped`、根は `failed`。案は増えない |
| LLM が 120 秒で終わらない | `structure` は `failed` (`llm-timed-out`)、`scene-graph` は `skipped`、根は `failed`。`fragments` の結果は残り、案は増えない |
| Anatomia が止まっている | `code-scenes` は `anatomia-unreachable` で `failed`、根は `succeeded`。地図と詳細は届く |
| 詳細の途中でシーンが一つ消される | その `scene-detail` だけが `failed`。`failedScenes` に 1 件 |
| 案ができた後、確定せずに仕様を読む | 仕様、版、断片の処理の状態は、呼ぶ前と同じ |
| 同じ project で二つ目を出す | `CHAIN_BUSY`。一つ目は続く |
| 同じ `chain` と `call` で出し直す | LLM を二度呼ばず、今の封筒を返す |
| LLM の途中で取り消す | 子プロセスが止まり、根は `cancelled`、`effect` は `none`。案は増えない |
| LLM の途中で Praeforma が再起動する | `ReadChain` は、`structure` が `interrupted` の `failed` の封筒を返す |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/spec-versions/reconstructions`。本文は空か `{ "sprintId" }`。LLM が終わるまで答えず、案の全体を 201 で返す。続きの地図と画面は、別の口 (`GET …/scene-map`、`GET …/layouts/{lid}/scene-editor`) を画面が順に読む |
| 今のエラー | 400 `invalid_reconstruction_scope`、`no_pending_fragments`、`domain_required`、`invalid_reconstruction_target`、`invalid_reconstruction_fragment`、`unaccounted_reconstruction_fragment`、404 `sprint_not_found`、413 `reconstruction_material_too_large`、429 `reconstruction_busy`、`llm_busy`、502 `invalid_reconstruction_response`、`llm_generation_failed`、`llm_generation_too_large`、503 `llm_writer_unavailable`、504 `llm_generation_timeout` |
| 今の相手 | 画面 (`web/src/lib/spec-versions-api.ts`)、Concordia (`src/glab-unity-hub/adapters/praeforma-specs.ts`)。**Concordia は本文に `{}` を送るので、いつも 400 `invalid_reconstruction_scope` になる。** 本文は空にするか、`sprintId` を入れる |
| 変わること | 1 秒で最初の結果が見える。504 と 502 が無くなり、単位の失敗として届く。案の全文は応答に入らず、番号で読む |
| 並べて動かす間 | 画面と Concordia を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## spec.proposal.register

| 項目 | 内容 |
|---|---|
| 目的 | 外で作った体系の案を、指した断片だけの資料と組にして登録する |
| 口 | `POST …/spec-versions/reconstructions/external` |
| 認可 | `owner`、`planner` |
| 副作用 | 確定前の案を一つ保存する。仕様は変えない |
| 使う相手 | `cli` (人と AI の作業)。画面とほかのサービスからの呼び出しは見つからなかった |
| 要求の大きさ | 4 MiB |
| 同時に進める数 | project ごとに 1 (体系の組み立てと同じ枠) |

LLM を呼ばないので `単発` とする。

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `fragmentIds` | 文字列の配列 | 必須 | 1〜500 件。重ならず、すべて未処理 |
| `plan.changes` | 配列 | 必須 | 100 件まで。`specId` (null 可)、`domainId`、`title` (1〜200)、`description` (1〜20000)、`fragmentIds` (1〜500)、`rationale` (1〜2000)、`measurements?`、`contracts?` |
| `plan.deferred` | `{ fragmentId, reason (1〜2000) }[]` | 必須 | 500 件まで |
| `plan.rejected` | 同上 | 任意 | 500 件まで |

知らない項目は拒否する。指した断片は、`changes`、`deferred`、`rejected` のどれかで、ちょうど一度だけ使う。
応答は 201 `{ proposal }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_reconstruction` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `invalid_reconstruction_target` | ドメインが無い、仕様が無い、仕様がそのドメインに属さない、同じ仕様を二度変える | 不可 | 案を直す |
| 400 | `invalid_reconstruction_fragment`、`unaccounted_reconstruction_fragment` | 断片の重なり、指していない断片、使い残し | 不可 | 案を直す |
| 400 | `domain_required` | 変更があるのに、ドメインが一つも無い | 不可 | ドメインを登録する |
| 409 | `reconstruction_fragment_unavailable` | 断片が無いか、処理済み | 不可 | 断片を読み直す |
| 413 | `reconstruction_material_too_large` | 仕様が 500 件を超える | 不可 | 対象を整理する |
| 429 | `reconstruction_busy` | 同じ project で案を作っている | 可 | 終わるのを待つ |

| 入力・状況 | 期待結果 |
|---|---|
| 断片 2 件を 1 件の変更と 1 件の保留に分けた案 | 201。仕様は変わらない |
| 断片を一つ使い残した案 | 400 `unaccounted_reconstruction_fragment`。何も保存しない |

## spec.proposal.read

| 項目 | 内容 |
|---|---|
| 目的 | 確定していない案の全文を読む |
| 口 | `GET …/spec-versions/reconstructions` |
| 認可 | `owner`、`planner` |
| 副作用 | なし |
| 使う相手 | `browser`、`Cc` |

`sprintId` を付けると、そのスプリントの案か、そのスプリントの断片だけを指した外の案を返す (新しい 50 件から探す)。
付けなければ、いちばん新しい未確定の案を返す。応答は `{ proposal }` で、無ければ `null`。

- 番号で一つを指すときは [`spec.proposal.item.read`](#specproposalitemread) を使う。後から別の案ができても、前の案を読める。
- 案は資料の全体を含むので、1 MiB を超えることがある。サービス間 transport に載せるときは、頁に分ける。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `sprint_not_found` | スプリントが無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 未確定の案が二つある | 新しい方を返す |
| すべて確定済み | `{ "proposal": null }` |

## spec.proposal.item.read

| 項目 | 内容 |
|---|---|
| 目的 | 案を番号で読む。確定した案も読める |
| 口 | `GET …/spec-versions/reconstructions/{rid}` |
| 認可 | `owner`、`planner` |
| 副作用 | なし |
| 使う相手 | まだ無い。[体系の組み立て](#specstructurecompose)が返す番号から、案の中身を読むために使う |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `part` | 文字列 | 任意 | `plan` (変更、保留、棄却) か `material` (資料)。省くと全部 |

応答は `{ proposal }` で、`proposal` は `{ id, plan, material, confirmedVersion }`。外で作った案には `fragmentScope` も付く。
`part` を付けると、選ばなかった方の項目が無い。`confirmedVersion` は確定した版で、まだなら `null`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_part` | `part` が決めた値でない | 不可 | 要求を直す |
| 404 | `reconstruction_not_found` | 案が無い、ほかの project の案 | 不可 | [`spec.proposal.read`](#specproposalread) で読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 新しい案ができた後に、前の番号で読む | 前の案 |
| 確定した案 | `confirmedVersion` に版が入る |
| `part=plan` | `material` の項目が無い |

## spec.proposal.confirm

| 項目 | 内容 |
|---|---|
| 目的 | 人が案を確かめ、そのまま仕様に反映する |
| 口 | `POST …/spec-versions/reconstructions/{rid}/confirm` |
| 認可 | `owner`、`planner` |
| 副作用 | 一つのトランザクションで、仕様の追加と更新、断片の処理の記録、版のマイナーの更新、履歴の追加を行う。変更の知らせを送る |
| 使う相手 | `browser` |

本文は要らない。応答は `{ version }` (例 `1.4.0`)。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `reconstruction_not_found` | 案が無い | 不可 | 案を読み直す |
| 409 | `reconstruction_already_confirmed` | 確定済み | 不可 | 不要 |
| 409 | `reconstruction_source_changed` | 案を作った後に、仕様、断片、ドメイン、版が変わった | 不可 | 案を作り直す |
| 409 | `spec_version_conflict` | 確定の途中で、ほかの書き込みと重なった | 不可 | 案を作り直す |
| 400 | `reconstruction_no_changes` | 変更も棄却も無い | 不可 | 案を作り直す |

### 案の状態

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| 未確定 | 確定、採否。資料が案と同じ | 仕様、断片の記録、版、履歴を書く | 確定済み | `{ version }` | 二度目は 409 |
| 未確定 | 確定、採否。資料が変わった | 無し | 変更なし | 409 `reconstruction_source_changed` | 案を作り直す |
| 確定済み | 確定、採否 | 無し | 変更なし | 409 `reconstruction_already_confirmed` | 不要 |

未確定の案を捨てる操作は無い。新しい案ができても、前の案は未確定のまま残る。

| 入力・状況 | 期待結果 |
|---|---|
| 作った直後の案を確定する | マイナーが 1 上がり、使った断片が `integrated` になる |
| 案を作った後に断片を一つ足して確定する | 409 `reconstruction_source_changed`。仕様は変わらない |
| 同じ案を二度確定する | 二度目は 409 `reconstruction_already_confirmed` |

## spec.proposal.decide

| 項目 | 内容 |
|---|---|
| 目的 | 案の変更ごとに採否を決めて確定する |
| 口 | `POST …/spec-versions/reconstructions/{rid}/decide` |
| 認可 | `owner`、`planner` |
| 副作用 | [`spec.proposal.confirm`](#specproposalconfirm) と同じ。落とした変更の断片は、理由付きの棄却として記録する |
| 使う相手 | `browser`、`Cc` (人の採否の中継) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `rejectedChanges` | `{ index:0 以上の整数, reason:1〜2000 字 }[]` | 必須 | 100 件まで。`[]` なら、すべて採る |

応答とエラーは `spec.proposal.confirm` と同じで、次が加わる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_reconstruction_decision` | 形が違う、番号が範囲の外、同じ番号が二度 | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| 3 件の変更のうち 1 件を理由付きで落とす | 2 件が仕様に入り、落とした分の断片は `rejected` になる |
| すべて落とす | 仕様は変わらず、版と履歴だけが進む |

## spec.version.list

| 項目 | 内容 |
|---|---|
| 目的 | 今の版と、変更の履歴を新しい順に読む |
| 口 | `GET …/spec-versions` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

`offset` は 0 以上の整数 (既定 0)。1 ページは 20 件で、`limit` は無い。応答は
`{ head, version, canEdit, hasMore, logs: { id, version, kind ("fragment-added"、"spec-added"、"reconstruction"、"release"), payload, created_at }[] }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_page` | `offset` が 0 以上の整数でない | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| 履歴が 21 件ある | 20 件と `hasMore: true` |
| 履歴が無い project | `version` は `0.0.0`、`logs` は空 |

## spec.release.create

| 項目 | 内容 |
|---|---|
| 目的 | 区切りを付け、メジャーを上げて履歴に残す。サービスの配布はしない |
| 口 | `POST …/spec-versions/releases` |
| 認可 | `owner`、`planner` |
| 副作用 | 版と履歴を書く |
| 使う相手 | `browser` |

要求は `expectedRevision` (0 以上の整数) と `note` (1〜2000 字) で、どちらも必須。応答は `{ version }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `release_note_required` | 要求の形が違う (`note` 以外の誤りも同じ code) | 不可 | 要求を直す |
| 409 | `spec_version_conflict` | 番号が今の版と違う | 不可 | 版を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 今の番号と覚え書きを送る | メジャーが 1 上がり、マイナーとパッチは 0 |
| 古い番号を送る | 409。何も変わらない |

## spec.fragment.list

| 項目 | 内容 |
|---|---|
| 目的 | 断片を、処理の状態つきで新しい順に読む |
| 口 | `GET …/spec-fragments` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser`、`Cc` (先頭の 100 件だけを読む) |

`limit`、`offset` は共通の決まりのとおりで、整数に限る。`disposition` は `pending`、`integrated`、`rejected` (省くと全部)。
応答は `{ items, hasMore, canEdit, limit, offset }`。`items` の各行は、断片に `disposition { state, reason, version }` を足した形。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_page` | `limit` か `offset` が整数でない | 不可 | 要求を直す |
| 400 | `invalid_disposition` | 決めた値でない | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| `disposition=pending` | 案に取り込まれていない断片だけ |
| 101 件ある project で `limit=100` | 100 件と `hasMore: true` |

## spec.fragment.counts

| 項目 | 内容 |
|---|---|
| 目的 | 処理の状態ごとの断片の数を読む |
| 口 | `GET …/spec-fragments/counts` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

要求の項目は無い。応答は `{ pending, integrated, rejected }`。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 断片が無い | すべて 0 |
| 一件を棄却して確定した後 | `rejected` が 1 |

## spec.fragment.cleanup.read

| 項目 | 内容 |
|---|---|
| 目的 | 未処理の断片の数と、自分が体系を組み立てられるかを読む |
| 口 | `GET …/spec-fragments/cleanup-todo` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

応答は `{ pendingCount, canReconstruct }`。`canReconstruct` は `owner` と `planner` で真。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 未処理が 3 件、`viewer` が読む | `{ "pendingCount": 3, "canReconstruct": false }` |

## spec.fragment.create

| 項目 | 内容 |
|---|---|
| 目的 | 断片を一つ足す |
| 口 | `POST …/spec-fragments` |
| 認可 | `viewer` 以外 |
| 副作用 | 断片を足し、版のパッチを上げる。変更の知らせを送る |
| 使う相手 | `browser`、`Cc` (仕様の下書き、Gen5、指示の断片)、Unity の拡張 |
| 要求の大きさ | 128 KiB |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `content` | 文字列 | 必須 | 1〜20000 字。空白だけは不可 |
| `sourceEventId` | UUID | 必須 | 送る側が付ける、出来事の番号 |

応答は、作れば 201、同じ `sourceEventId` を同じ内容で送れば 200 で、どちらも `{ fragment, replayed }`。
`source` はいつも `pf` になり、呼び出し元が選べない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_fragment` | 要求の形が違う | 不可 | 要求を直す |
| 409 | `fragment_event_conflict` | 同じ `sourceEventId` で、内容か作った人が違う | 不可 | 新しい番号で送る |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ要求を二度送る | 二度目は 200 `replayed: true`。断片は一つ |
| 同じ番号で違う内容を送る | 409。前の断片は変わらない |
| 個人用モードで、`Origin` を付けずにサービスから送る | 403 `local_origin_required` |

## spec.fragment.implementation.update

| 項目 | 内容 |
|---|---|
| 目的 | 断片が実装済みかどうかと、その根拠を記録する |
| 口 | `PATCH …/spec-fragments/{fid}/implementation` |
| 認可 | `viewer` 以外 |
| 副作用 | 断片の実装の状態を書き、`revision` を 1 上げる |
| 使う相手 | `browser` |
| 要求の大きさ | 32 KiB |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `expectedRevision` | 整数 | 必須 | 1 以上 |
| `implementationState` | 文字列 | 必須 | `unverified`、`unimplemented`、`implemented` |
| `implementationEvidence` | 文字列 | 必須 | 4000 字まで。`implemented` では空白だけは不可 |

応答は `{ fragment }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_implementation_state` | 要求の形が違う、根拠が無い | 不可 | 要求を直す |
| 404 | `fragment_not_found` | 断片が無い | 不可 | 一覧を読み直す |
| 409 | `fragment_revision_conflict` | 番号が違う | 不可 | 読み直して出し直す |

| 入力・状況 | 期待結果 |
|---|---|
| `implemented` を根拠付きで送る | `revision` が 1 上がる |
| 古い番号を送る | 409。何も変わらない |

## spec.sprint.list

| 項目 | 内容 |
|---|---|
| 目的 | スプリントを、断片の件数つきで新しい順に読む |
| 口 | `GET …/spec-sprints` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

新しい 100 件だけを返す。ページの指定も、続きがあることを示す項目も無い。応答は `{ items, canEdit, canReconstruct }`。
固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| スプリントが無い | `items` は空 |
| 101 件ある | 新しい 100 件。残りがあることは分からない |

## spec.sprint.read

| 項目 | 内容 |
|---|---|
| 目的 | スプリント一つと、その断片を読む |
| 口 | `GET …/spec-sprints/{sid}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

応答は `{ sprint, fragments, canEdit, canReconstruct }`。`fragments` の各行は、断片に `reconstructed` (真偽) を足した形。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `sprint_not_found` | スプリントが無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 確定に使った断片を含む | その行の `reconstructed` が真 |
| 別の project のスプリント | 404 |

## spec.sprint.unassigned.list

| 項目 | 内容 |
|---|---|
| 目的 | どのスプリントにも入っていない、未処理の断片を読む |
| 口 | `GET …/spec-sprints/unassigned` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

新しい 200 件だけを返す。応答は `{ items }`。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 断片をスプリントに入れた後 | その断片は出ない |

## spec.sprint.create

| 項目 | 内容 |
|---|---|
| 目的 | スプリントを作り、断片を入れる |
| 口 | `POST …/spec-sprints` |
| 認可 | `viewer` 以外 |
| 副作用 | スプリントと断片の結び付けを、一つのトランザクションで書く |
| 使う相手 | `browser` |
| 要求の大きさ | 32 KiB |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `title` | 文字列 | 必須 | 1〜200 字 (前後の空白は除く) |
| `goal` | 文字列 | 任意 | 2000 字まで |
| `fragmentIds` | 文字列の配列 | 任意 | 200 件まで |

応答は 201 `{ sprint }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_sprint` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `fragment_not_found` | 断片が無い | 不可 | 一覧を読み直す |
| 409 | `fragment_in_other_sprint`、`spec_version_conflict` | 別のスプリントに入っている、同時に入れられた | 不可 | 読み直す |

同じ要求を二度送ると、二つできる (`fragmentIds` があれば、二度目は 409)。

| 入力・状況 | 期待結果 |
|---|---|
| 未所属の断片 2 件を入れて作る | `counts.total` が 2 |
| 別のスプリントの断片を含む | 409。スプリントもできない |

## spec.sprint.fragment.add

| 項目 | 内容 |
|---|---|
| 目的 | スプリントに断片を足す |
| 口 | `POST …/spec-sprints/{sid}/fragments` |
| 認可 | `viewer` 以外 |
| 副作用 | 断片の結び付けを書く |
| 使う相手 | `browser` |
| 要求の大きさ | 32 KiB |

要求は `fragmentIds` (1〜200 件)。すでに同じスプリントに入っている断片は、そのままにする。応答は `{ sprint }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_sprint_fragments` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `sprint_not_found`、`fragment_not_found` | 対象が無い | 不可 | 一覧を読み直す |
| 409 | `fragment_in_other_sprint`、`spec_version_conflict` | 別のスプリントに入っている、同時に入れられた | 不可 | 読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ断片を二度足す | 二度目も 200。数は変わらない |

## spec.sprint.fragment.remove

| 項目 | 内容 |
|---|---|
| 目的 | スプリントから断片を外す |
| 口 | `DELETE …/spec-sprints/{sid}/fragments/{fid}` |
| 認可 | `viewer` 以外 |
| 副作用 | 断片の結び付けを消す。断片は残る |
| 使う相手 | `browser` |

応答は `{ sprint }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `sprint_not_found`、`fragment_not_in_sprint` | 対象が無い | 不可 | 読み直す |
| 409 | `fragment_already_structured` | 体系に取り込んだ断片 | 不可 | 外せない |
| 409 | `spec_version_conflict` | 同時に取り込まれた、外された | 不可 | 読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 取り込んだ断片を外す | 409。結び付けは残る |
