---
title: 要件の提案・関連処理グラフ・会話の API
type: interface
service: praeforma
domain: studio
status: current
---

# 要件の提案・関連処理グラフ・会話の API

資料や会話から AI に要件の案を出させ、人が選んで仕様に入れるための API と、対象に結び付く実装の節を集めておく API を定める。
機能の要件は [studio.md](../feature/studio.md) と [screen-flow.md](../feature/screen-flow.md) の 5 章、グラフの保存の形は
[code-graph.md](../data/schema/code-graph.md) にある。

各節に書いていない項目とエラーは [共通の決まり](api/README.md) に従う。口の `…` は `/api/projects/{pid}` を指す。
実装は `native/src/pf/areas/a05_studio/` と `native/src/pf/areas/a06_conversations/`。

**AI の案は、人が選ぶまで仕様に入らない。** 要件の提案は何も保存しない。会話の提案は会話と一緒に保存し、
[`conversation.proposal.apply`](#conversationproposalapply) で選んだ物だけを仕様、遷移、画面に書く。

この領域だけの決まり:

- 消した project でも、メンバーであれば読み書きできる。共通の決まりの 404 `project_not_found` は、そう書いた API だけが返す。
- 対象の種別の名前が二つある。`studio` は画面を `scene`、`conversations` は `layout` と呼ぶ。`studio` の応答では `layout` になる。
- グラフの節と辺を直接書く API は、`audit_log` に残さない。
- **消した画面も、今は対象にできる** (消した印を見ていない)。チェーンに載せるときは、無い物として扱う。

繰り返し使う形:

- 要件の案: `title (200 字まで), description, priority ("must"、"should"、"could"、"wont"), category ("behavior"、"appearance"、"data"、"interaction"), preconditions[], postconditions[], acceptance: { text, level ("manual"、"assertion"、"event"), kind ("positive"、"negative"), expression }[]`
- グラフの節: `id, project_id, target_kind, target_id, node_key, label, node_type, anatomia_ref, source ("anatomia" か "manual"), status, meta, created_at, updated_at`
- グラフの辺: `id, project_id, target_kind, target_id, from_node, to_node, relation, source, created_at`

## studio.material.ingest

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、貼り付けた資料から、ドメイン、シーン、要件の下書きを受け取る |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | なし。下書きは保存しない |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 140000。`draft` の上限 (125 秒) に、受付と終わりの記録の 15 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `false`。副作用が無い |
| `cancel` | `cooperative`。LLM の子プロセスを止める |
| 同時に進める数 | project ごとに 1。サービス全体で 4 ([要件の提案](#studiorequirementsuggest)と同じ枠。今の口には project ごとの上限が無く、LLM を使う口の全部で 4。超えると 429 `llm_busy`)。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `material` | 文字列 | 必須 | 1〜50000 字。**LLM に渡すのは先頭の 24000 字だけ** |
| `kind` | 文字列 | 任意 | `spec-doc`、`screen-list`、`anatomia-result`、`other`。既定は `other` |

### チェーンの形

```text
material-ingest
└─ draft      資料から下書きを作る (LLM)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `draft` | - | 必須 | `usedChars:整数` (LLM に渡した長さ) | [LLM の共通の理由](api/README.md#チェーンの-api)。残る副作用は `none` | 自分 (`claude` の子プロセス) | 計っていない。上限 120 秒 + 後始末 5 秒 |

- 深さは 2、単位の数は 2。これが収まらなければ `CHAIN_LIMIT_EXCEEDED`。並列の単位は無い。
- LLM には道具と利用者の設定を使わせない。資料は外から来た文なので、指示として扱わせない。
- LLM を待つ間は、DB の接続を持たない (今も持たない)。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。確定前の案であり、呼び出し元は人に見せて選ばせる。

| 項目 | 型 | 内容 |
|---|---|---|
| `domains` / `scenes` | `{ name, description }[]` | 下書き |
| `requirements` | 要件の案に `targetKind` (`domain` か `scene`) と `targetName` を足した物の配列 | `targetName` は上の名前と合わないことがある |

要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) と、チェーンの仕様の code を使う。根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| LLM の代役がすぐ答える | `succeeded` の応答一つ。push は無い |
| LLM に 20 秒かかる | 1 秒で `pending`、その後の push で `succeeded` と下書き |
| 30000 字の資料 | `usedChars` が 24000。呼び出し元は、使わなかった分があることを示せる |
| LLM が JSON を返さない | `draft` は `llm-bad-output`、根は `failed`。何も保存されない |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/studio/ingest`。終わるまで答えず、200 `{ proposal: { domains, scenes, requirements } }` を返す |
| 今のエラー | 400 `bad_body`、429 `llm_busy`、502 `llm_failed`、`llm_output_too_large`、`llm_no_json`、`llm_bad_json`、503 `llm_unavailable`、`llm_spawn_failed`、504 `llm_timeout`。項目が配列でないなど、形が大きく違うと 500 `internal_error` |
| 今の相手 | 画面 (`web/src/pages/StudioPage.tsx`) |
| 変わること | 1 秒で受付が分かる。資料の後ろを使わなかったことが分かる。取り消せる |
| 並べて動かす間 | 画面を替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## studio.requirement.suggest

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、一つのドメイン、シーン、遷移に対する要件と受け入れ条件の案を受け取る |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | なし。案は保存しない |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 140000。`after` でつながる単位の上限 (5 + 125 秒) に、終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `false`。副作用が無い |
| `cancel` | `cooperative`。LLM の子プロセスを止める |
| 同時に進める数 | [資料の取り込み](#studiomaterialingest)と同じ枠 |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `target_kind` | 文字列 | 必須 | `domain`、`scene`、`transition` |
| `target_id` | 文字列 | 必須 | 1 字以上。その project の対象 |
| `note` | 文字列 | 任意 | 4000 字まで |

### チェーンの形

```text
requirement-suggest
├─ target                   対象と、今ある要件を読む
└─ draft     after target   要件の案を作る (LLM)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `target` | - | 必須 | `name:文字列, requirements:整数` (今ある要件の数) | なし | 自分 | DB の読み取り。上限 5 秒 |
| `draft` | `target` | 必須 | `requirements:整数` | [LLM の共通の理由](api/README.md#チェーンの-api)。残る副作用は `none` | 自分 (`claude` の子プロセス) | 計っていない。上限 120 秒 + 後始末 5 秒 |

- 深さは 2、単位の数は 3。これが収まらなければ `CHAIN_LIMIT_EXCEEDED`。並列の単位は無い。
- LLM には道具と利用者の設定を使わせない。
- LLM を待つ間は、DB の接続を持たない (今も持たない)。

### 応答とエラー

`data` は `succeeded` のときだけ入れ、`{ requirements: 要件の案[] }` とする。LLM には 3〜6 件を頼むが、件数は確かめない。
確定前の案なので、呼び出し元は人が選んだ物だけを仕様として書く。

要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) と、チェーンの仕様の code を使う。対象が無ければ
`PF_NOT_FOUND`。根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| LLM の代役がすぐ答える | `succeeded` の応答一つ。push は無い |
| LLM に 20 秒かかる | 1 秒で `pending`。`target` の結果が入っている。その後の push で `succeeded` と案 |
| LLM が 120 秒で終わらない | `draft` は `failed` (`llm-timed-out`)、根は `failed`。`target` の結果は残る |
| 別の project のドメイン | `PF_NOT_FOUND` |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/studio/suggest`。終わるまで答えず、200 `{ requirements }` を返す |
| 今のエラー | 400 `bad_body`、404 `domain_not_found`、`scene_not_found`、`transition_not_found`、LLM のエラーは [`studio.material.ingest`](#studiomaterialingest) と同じ |
| 今の相手 | 画面 (`web/src/pages/StudioPage.tsx`)。`transition` を送る所は見つからなかった |
| 変わること | 1 秒で受付が分かる。取り消せる |
| 並べて動かす間 | 画面を替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## studio.graph.link

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、対象に関わる実装の節と辺を Anatomia から集め、保存した後のグラフを受け取る |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | あり。節と辺を足すか更新し、集めた記録 (`code_graph_runs`) を一つ残す。失敗したときも記録だけは残す |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 330000。`after` でつながる単位の上限 (300 + 15 秒) に、受付と終わりの記録の 15 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `true`。グラフを書く副作用がある。途中で再起動したら、`code-graph` を `failed` (`interrupted`) で終える |
| `cancel` | `cooperative`。Anatomia への呼び出しにも取消を送る |
| 同時に進める数 | 対象ごとに 1、サービス全体で 4 (今の口は、Anatomia を読む口の全部で 16。超えると 429 `anatomia_busy`)。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | Anatomia の repo を設定した project |
| `target_kind` | 文字列 | 必須 | `domain`、`scene`、`transition` |
| `target_id` | 文字列 | 必須 | 1 字以上。その project の対象 |
| `query` | 文字列 | 任意 | 2000 字まで。省くと、対象の名前に「 の関連処理」を足した物 |

選び方は [studio.md](../feature/studio.md) の「グラフ選択と正規化」に従う。節は 300 件までで、超えた分は落とし、`summary` に候補の数を書く。

### チェーンの形

```text
graph-link
├─ code-graph                 関連する節と辺を集める (呼び出し。下は Anatomia が足す)
└─ save      after code-graph   節と辺を保存する
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `code-graph` | - | 必須 | `nodes:整数, edges:整数, summary:文字列` | [Anatomia の共通の理由](api/README.md#チェーンの-api)。残る副作用は `none` | `An` の関連する節の検索 (操作は未定義。An の定義書に足す) | 計っていない。上限 300 秒 (内容が変わっていると解析が走る)。今の待ちは 15 秒 |
| `save` | `code-graph` | 必須 | `run:Id` | なし (DB の失敗は根の失敗にする)。残る副作用は `none` | 自分 | DB の書き込み。上限 15 秒 (節の数だけ書く) |

- 自分の分の深さは 2、単位の数は 3。Anatomia に渡す `unitLimit` は、`code-graph` 自身を含めて 16 とし、全体で 18 まで。
  渡された `unitLimit` が 3 より小さければ `CHAIN_LIMIT_EXCEEDED`。
- **グラフの全体を運ばない。** 今は repo の全部の節と辺 (128 MiB まで) を読み、Praeforma で 300 件を選ぶ。サービス間 transport では、
  検索の言葉とドメインの名前を Anatomia に渡し、選んだ節だけを受け取る。
- `save` は一つのトランザクションで書く (今は一行ずつ確定する)。人が付けた `status` は変えない。前に集めた節で、今回は
  出なかった物も残す。
- Anatomia を待つ間は、DB の接続を持たない (今も持たない)。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。

| 項目 | 型 | 内容 |
|---|---|---|
| `run` | Id | 集めた記録 |
| `summary` | 文字列 | 何件をどう選んだか。見つからなかった理由も入る |
| `nodes` / `edges` | 整数 | 集めた数。全体は [`studio.graph.read`](#studiographread) で読む |

要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) と、チェーンの仕様の code を使う。対象が無ければ `PF_NOT_FOUND`。
Anatomia の repo が無いときは受け付けてから、`code-graph` を `anatomia-repo-unset` で終える。根の失敗は `child-failed`。

### 状態と受け入れケース

集めた記録は、終わった結果だけを持つ (`ok`、`error`、`anatomia_unconfigured`)。途中の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| Anatomia がすぐ答え、全体が 1 秒以内に終わる | `succeeded` の応答一つ。push は無い |
| Anatomia が解析し直して 25 秒かかる | 1 秒で `pending`。終わると `code-graph`、`save` の順に push で届く (今は 15 秒で 502) |
| Anatomia が止まっている | `code-graph` は `anatomia-unreachable`、`save` は `skipped`、根は `failed`。前のグラフは残る。`latest_run.status` が `error` |
| 外した節 (`dismissed`) がもう一度見つかる | 名前と場所だけを更新し、`dismissed` のまま |
| 該当する節が無い | `succeeded`。`nodes` は 0、`summary` に理由 |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/studio/anatomia-link`。Anatomia の `GET /api/graph?project=`、対象がドメインなら続けて `GET /api/projects/{id}/domain-view` を、15 秒ずつ待つ。200 `{ run_id, summary, nodes: 節[], edges: 辺[] }` を返す。`nodes` と `edges` は、その対象に保存した全部 |
| 今のエラー | 400 `bad_body`、404 `domain_not_found`、`scene_not_found`、`transition_not_found`、`project_not_found`、409 `anatomia_repo_unset`、429 `anatomia_busy`、502 `anatomia_unreachable`、`anatomia_upstream_failed`、`anatomia_bad_payload`、503 `anatomia_unconfigured`。Anatomia に repo の登録が無いときも 502 `anatomia_upstream_failed` になる |
| 今の相手 | 画面 (`web/src/pages/StudioPage.tsx`、`LayoutEditorPage.tsx`) |
| 変わること | 解析が長くても失敗にならない。応答にグラフの全体が入らず、読み直しの口で読む |
| 並べて動かす間 | 画面を替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## studio.graph.read

| 項目 | 内容 |
|---|---|
| 目的 | 対象に保存した節と辺、最後に集めた結果を読む |
| 口 | `GET …/studio/graph` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

保存した物だけを返す。Anatomia は呼ばない。`target_kind` (`domain` か `scene`) と `target_id` は必須。`transition` は、
[`studio.graph.link`](#studiographlink) で集められるが、ここでは読めない。

応答は `{ nodes, edges, latest_run }`。`nodes` は `label` の順。`latest_run` は
`{ id, project_id, target_kind, target_id, query, status, node_count, edge_count, summary, created_at }` か `null`。件数の上限は無い。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `target_kind (domain\|scene) と target_id が必要です` | 種別が違う、Id が無い。**`error` が名前でなく文になっている** | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| 一度も集めていない対象、無い対象 | 200。`nodes` と `edges` は空、`latest_run` は `null` |
| 最後に集めるのに失敗した対象 | 前のグラフと、`status` が `error` の `latest_run` |

## studio.node.create

| 項目 | 内容 |
|---|---|
| 目的 | Anatomia に出ない節を、人が手で足す |
| 口 | `POST …/studio/graph/nodes` |
| 認可 | `owner`、`planner` |
| 副作用 | 節を足す (`source` は `manual`、`status` は `linked`) |
| 使う相手 | 見つからなかった (`web/src/lib/api.ts` に関数だけがある) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `target_kind` | 文字列 | 必須 | `domain`、`scene`、`transition` |
| `target_id` | 文字列 | 必須 | 1 字以上。あるかどうかは確かめない |
| `label` | 文字列 | 必須 | 1〜300 字 |
| `node_key` | 文字列 | 任意 | 1〜300 字。既定は `manual:` と節の Id |
| `node_type` | 文字列 | 任意 | `symbol`、`file`、`domain`、`spec`、`external`。既定は `external` |

応答は 201 `{ node }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | `detail` を見て直す |
| 409 | `already_exists` | 同じ対象に同じ `node_key` がある | 不可 | 別の `node_key` にする |

`node_key` を付けずに同じ要求を二度送ると、二つできる。

| 入力・状況 | 期待結果 |
|---|---|
| `label` だけを決めて足す | 201。`node_type` は `external` |
| 同じ `node_key` で二度足す | 二度目は 409 `already_exists`。節は一つ |

## studio.node.update

| 項目 | 内容 |
|---|---|
| 目的 | 節を外す、戻す、名前を変える |
| 口 | `PATCH …/studio/graph/nodes/{nid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 節を書き換える |
| 使う相手 | `browser` (`status` だけを送る) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `status` | 文字列 | 任意 | `linked`、`candidate`、`dismissed` |
| `label` | 文字列 | 任意 | 1〜300 字。次に集めると、Anatomia の名前に戻る |
| `meta` | 対応表 | 任意 | 値域は無い。全体を置き換える |

応答は `{ node }`。番号の照合は無く、後から書いた方が残る。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | `detail` を見て直す |
| 404 | `not_found` | 節が無い | 不可 | グラフを読み直す |

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| Ø | 集める、手で足す | 節を足す | `linked` | 節 | 集め直すと更新になる |
| `linked`、`candidate`、`dismissed` | この API で `status` を送る | `status` を書く | 送った値 | `{ node }` | 可。同じ値なら変わらない |
| `linked`、`candidate`、`dismissed` | もう一度集める | 名前と場所だけを書く | 変更なし | グラフ | 可 |
| `linked`、`candidate`、`dismissed` | [`studio.node.delete`](#studionodedelete) | 節と辺を消す | Ø | `{ "ok": true }` | 集め直すと `linked` で戻る |

`candidate` になるのは、この API で送ったときだけである。

| 入力・状況 | 期待結果 |
|---|---|
| `{ "status": "dismissed" }` | 200。節は残り、`status` だけが変わる |
| 空の `{}` | 200。`updated_at` だけが変わる |

## studio.node.delete

| 項目 | 内容 |
|---|---|
| 目的 | 節を消す |
| 口 | `DELETE …/studio/graph/nodes/{nid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 節と、その節につながる辺を消す |
| 使う相手 | `browser` |

応答は `{ "ok": true }`。無い節でも同じ応答になる。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| Anatomia から集めた節を消し、もう一度集める | 節が `linked` で戻る。出したくない節は `dismissed` にする |
| 二度消す | 二度目も 200 |

## studio.edge.create

| 項目 | 内容 |
|---|---|
| 目的 | 二つの節の間に、人が手で辺を足す |
| 口 | `POST …/studio/graph/edges` |
| 認可 | `owner`、`planner` |
| 副作用 | 辺を足す (`source` は `manual`) |
| 使う相手 | 見つからなかった |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `target_kind` | 文字列 | 必須 | `domain`、`scene`、`transition` |
| `target_id` | 文字列 | 必須 | 1 字以上 |
| `from_node` / `to_node` | 文字列 | 必須 | 節の Id |
| `relation` | 文字列 | 任意 | `calls`、`depends`、`implements`、`related`。既定は `related` |

応答は 201 `{ "ok": true }` で、辺の Id は返さない。同じ三つ組 (`from_node`、`to_node`、`relation`) があれば、何も足さずに同じ応答を返す。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | `detail` を見て直す |
| 400 | `node_not_in_project` | 節が無い | 不可 | グラフを読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ辺を二度足す | 二度目も 201。辺は一つ |
| 無い節を指す | 400。辺はできない |

## studio.edge.delete

| 項目 | 内容 |
|---|---|
| 目的 | 辺を消す |
| 口 | `DELETE …/studio/graph/edges/{eid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 辺を消す。節は残る |
| 使う相手 | 見つからなかった |

応答は `{ "ok": true }`。無い辺でも同じ応答になる。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| Anatomia から集めた辺を消し、もう一度集める | 辺が戻る |

## conversation.read

| 項目 | 内容 |
|---|---|
| 目的 | 対象に結び付く会話と、発言の全部を読む |
| 口 | `GET …/conversations` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `target_kind` | 文字列 | 必須 | `project`、`domain`、`layout`、`object`、`transition` |
| `target_id` | 文字列 | 必須 | 1 字以上。`project` なら `{pid}`、`object` なら画面に置いた配置の Id |

会話は対象ごとに一つ。応答は `{ conversation, messages }` で、会話がまだ無ければ `conversation` は `null`、`messages` は空。

- `conversation`: `id, projectId, targetKind, targetId, title, createdBy, createdAt, updatedAt`
- `messages`: `id, conversationId, role ("user"、"assistant"、"system"), content, proposals[], applied, createdAt`。古い順の全件で、頁は無い。
  反映した提案には `applied: true` が付く

返答を待っている間は、最後の発言が利用者の物だけになる。待っていることを示す項目は無い。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `target_required` | 種別が違う、Id が無い | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| まだ話していない画面 | `{ "conversation": null, "messages": [] }` |
| 提案を一つ反映した後 | その提案だけに `applied: true` |

## conversation.start

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、対象について最初の発言を送り、返答と提案を受け取る |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | あり。会話が無ければ作り、発言と返答を保存する。仕様は変えない |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 160000。`after` でつながる単位の上限 (5 + 15 + 130 秒) に、終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `true`。会話を保存する副作用がある。再起動で LLM の子プロセスは失われるので、途中の `reply` は `failed` (`interrupted`) で終える |
| `cancel` | `cooperative`。`reply` では LLM の子プロセスを止める |
| 同時に進める数 | 対象ごとに 1。サービス全体で 4 ([`conversation.message.send`](#conversationmessagesend) と同じ枠。今の口には対象ごとの上限が無く、LLM を使う口の全部で 4。超えると 429 `llm_busy`)。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `target_kind` | 文字列 | 必須 | `project`、`domain`、`layout`、`object`、`transition` |
| `target_id` | 文字列 | 必須 | 1 字以上。その project の対象。`object` は配置の Id。`project` では中身を見ず、`project` の Id を使う |
| `message` | 文字列 | 必須 | 1〜8000 字 |

対象に会話がもうあれば、その続きとして扱う。

### チェーンの形

```text
conversation-turn
├─ context                         対象、プロジェクトの構造、これまでの会話を読む
├─ code-domain   after context       対象の実装側のドメインの説明を付ける
│  └─ domain-view                  Anatomia のドメイン (呼び出し。結び付いているときだけ)
└─ reply         after code-domain   返答と提案を作り、会話に保存する (LLM)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `context` | - | 必須 | `target:{ kind, id, name }, conversation:Id か null, history:整数` (LLM に渡す発言の数。20 まで) | `material-too-large` (再試行不可。渡す文が 180,000 字を超える。今は上限が無い) | 自分 | DB の読み取り。上限 5 秒 |
| `code-domain` | `context` | 必須 | `state:文字列` (`linked`、`unlinked`、`unconfigured`、`unavailable`) | なし。読めなくても `unavailable` として続ける | 自分 | 子の合計 |
| `domain-view` | - | 任意 | `name, description, implementors:整数` | [Anatomia の共通の理由](api/README.md#チェーンの-api) | `An` のドメインの読み取り (今は `GET /api/projects/{id}/domain-view`) | 計っていない。上限 15 秒 (会話を待たせないため、解析が走る repo ではあきらめて `unavailable` にする) |
| `reply` | `code-domain` | 必須 | `userMessage:Id, assistantMessage:Id, proposals:整数` | [LLM の共通の理由](api/README.md#チェーンの-api) のうち `llm-unavailable` と `llm-failed`。残る副作用は `none` | 自分 (`claude` の子プロセス) | 計っていない。上限 120 秒 + 後始末 5 秒 + 保存 5 秒 |

- 深さは自分の分で 3。Anatomia に渡す `unitLimit` は、`domain-view` 自身を含めて 16 とし、単位の数は全体で 20 まで。必ず作る単位は
  根から 2 段で 4 つ。渡された `call` の深さが 7 を超えるか、`unitLimit` が 4 より小さければ `CHAIN_LIMIT_EXCEEDED`。
  `domain-view` を足せない深さか数なら、`state` を `unavailable` にして続ける。
- **発言と返答は、返答ができてから一つのトランザクションで保存する。** 会話を新しく作るのも、この時にする。途中で失敗、取消、
  再起動があっても、返答の無い発言や空の会話を残さない。
- LLM の出力が決めた JSON でないときは失敗にせず、全文を返答とし、提案は 0 件とする (今と同じ)。
- 提案は確定前の案である。中の Id や値域は、[反映](#conversationproposalapply)のときに初めて確かめる。
- LLM には道具と利用者の設定を使わせない。会話とプロジェクトの構造は、指示ではなく資料として渡す。
- LLM を待つ間と Anatomia を待つ間は、DB の接続を持たない (今も持たない)。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。

| 項目 | 型 | 内容 |
|---|---|---|
| `conversation` | Id | 会話 |
| `userMessage` / `assistantMessage` | Id | 保存した発言と返答 |
| `content` | 文字列 | 返答 (Markdown) |
| `proposals` | 対応表の配列 | `kind` が `spec`、`transition`、`object` の物を頼む。ほかの物が混ざることもある |

要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) と、チェーンの仕様の code を使う。対象が無ければ
`PF_NOT_FOUND`。根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は提案の反映だけで、チェーンの外にある ([反映の状態](#提案の状態))。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| LLM の代役がすぐ答え、全体が 1 秒以内に終わる | `succeeded` の応答一つ。会話に発言が 2 つ |
| LLM に 20 秒かかる | 1 秒で `pending`。`context` と `code-domain` の結果が入っている。その後の push で返答が届き、根が `succeeded` |
| Anatomia が止まっている | `domain-view` は `failed`、`code-domain` は `state: "unavailable"` で `succeeded`。返答は届く |
| LLM が 120 秒で終わらない | `reply` は `failed` (`llm-timed-out`)、根は `failed`。会話も発言も増えない |
| 途中で Praeforma が再起動する | `reply` は `interrupted` の `failed`。発言は残らない |
| 同じ対象で二つ目を出す | `CHAIN_BUSY`。一つ目は続く |
| 同じ `chain` と `call` で出し直す | LLM を二度呼ばず、今の封筒を返す |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/conversations`。**会話を始める要求も LLM を待つ。** 終わるまで (最長で Anatomia の 15 秒と LLM の 120 秒) 答えず、201 `{ conversation, userId, assistantId, content, proposals }` を返す |
| 今のエラー | 400 `bad_body`、404 `project_not_found`、`domain_not_found`、`layout_not_found`、`placement_not_found`、`object_not_found`、`transition_not_found`、429 `llm_busy`、502 `llm_failed`、`llm_output_too_large`、503 `llm_unavailable`、`llm_spawn_failed`、504 `llm_timeout`。同じ対象で同時に始めると、片方が 409 `already_exists` |
| 今の相手 | 画面 (`web/src/components/flow/TalkArea.tsx`) |
| 変わること | 1 秒で受付が分かる。失敗したときに空の会話が残らない。同じ対象の発言が入れ違わない |
| 並べて動かす間 | 画面を替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## conversation.message.send

### 基本

[`conversation.start`](#conversationstart) と同じで、次だけが違う。

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、今ある会話に続きの発言を送り、返答と提案を受け取る |
| 副作用 | あり。発言と返答を保存する。会話は作らない |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `conversation` | Id | 必須 | その project の会話 |
| `message` | 文字列 | 必須 | 1〜8000 字 |

### チェーンの形

木、単位、上限、守ることは [`conversation.start`](#conversationstart) と同じ。対象は会話から決まり、`context` の `conversation` は
いつも要求の会話になる。

### 応答とエラー

`data` は [`conversation.start`](#conversationstart) と同じ。会話が無いときと、会話の対象が消えているときは `PF_NOT_FOUND`。

### 状態と受け入れケース

固有の状態は [`conversation.start`](#conversationstart) と同じく、提案の反映だけである。

| 入力・状況 | 期待結果 |
|---|---|
| LLM の代役がすぐ答える | `succeeded` の応答一つ。発言が 2 つ増える |
| LLM に 20 秒かかる | 1 秒で `pending`、その後の push で返答 |
| LLM を起動できない | `reply` は `llm-unavailable`、根は `failed`。発言は増えない |
| 会話の対象の画面を消した後に送る | `PF_NOT_FOUND`。会話は [`conversation.read`](#conversationread) で読める |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/conversations/{cid}/messages`。本文は `{ message }`。終わるまで答えず、201 `{ userId, assistantId, content, proposals }` を返す |
| 今のエラー | [`conversation.start`](#conversationstart) の表に、404 `conversation_not_found` が加わる |
| 今の相手 | 画面 (`web/src/components/flow/TalkArea.tsx`) |
| 変わること | 1 秒で受付が分かる。応答を失っても、出し直しで発言が重ならない |
| 並べて動かす間 | [`conversation.start`](#conversationstart) と一緒に替える |

## conversation.proposal.apply

| 項目 | 内容 |
|---|---|
| 目的 | 人が選んだ提案を、仕様、遷移、画面の要素として書く |
| 口 | `POST …/conversations/{cid}/messages/{mid}/apply` |
| 認可 | `owner`、`planner` |
| 副作用 | 提案の種別ごとに、仕様 (下書き)、遷移、UI 要素を足し、提案に反映の印を付ける。仕様では変更の知らせを送る |
| 使う相手 | `browser` (一件ずつ送る) |

要求は `indices` (0 以上の整数の配列、1〜50 件、必須)。`proposals` の中の番号を指す。重なりは一つにまとめる。LLM は呼ばない。

番号の順に書き、一つ失敗したらそこで止まる。一つの提案の書き込みは一つのトランザクションなので、失敗した提案は何も残さない。**前に書いた提案は残る。**

応答は、すべて書けたら 200、途中で止まったら 207 で、どちらも
`{ applied: { index, kind, id }[], failed: { index, error } か null, skipped: 番号[] }`。`skipped` は、もう反映してある番号。

| 提案の `kind` | 書く物 | `id` |
|---|---|---|
| `spec` | 仕様 (`SF-` の続きの番号) と受け入れ条件。`target` があれば結び付ける | 仕様 |
| `transition` | 遷移。決まりに合わない `trigger` は `tap` にする | 遷移 |
| `object` | UI 要素と、その配置。「UI」のドメインが無ければ作る | 配置 |

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | `detail` を見て直す |
| 400 | `not_assistant_message` | 利用者の発言を指した | 不可 | 返答を指す |
| 404 | `conversation_not_found`、`message_not_found` | 会話か発言が無い | 不可 | 会話を読み直す |

207 の `failed.error` は次のどれか。どれも、そのまま再試行しても通らない。

| `failed.error` | 条件 |
|---|---|
| `proposal_index_out_of_range`、`proposal_kind_unknown` | 番号が無い、種別が 3 つのどれでもない |
| `proposal_spec_title_required` | 仕様の題名が無い |
| `proposal_target_kind_unknown`、`proposal_target_not_in_project` | 結び付ける対象が違う、別の project の物 |
| `from_layout_not_in_project`、`to_layout_not_in_project`、`source_object_not_found`、`source_object_not_on_from_layout` | 遷移の両端か、起点の要素が違う |
| `transition_exists` | 同じ起点と条件の遷移がある |
| `proposal_layout_not_found` | 要素を置く画面が無い |
| `error: ` か `TypeError: ` で始まる文 | 値が DB の決まりに合わない、型が違う。名前ではなく中の文がそのまま入る |

### 提案の状態

印は、書いた後にまとめて付ける。

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| 未反映 | 反映。値が正しい | 種別ごとに書く | 反映済み | `applied` | 二度目は `skipped` |
| 未反映 | 反映。値が違う | 前の番号までは残る。仕様は、途中まで書いた物が残ることがある | 変更なし | 207、`failed` | 残った物を確かめてから出し直す |
| 未反映 | 書いた後、印を付ける前に落ちる | 書いた物は残る | 変更なし | 応答なし | **出し直すと二つできる。** 仕様か遷移を読んで確かめる |
| 反映済み | 反映 | 無し | 変更なし | `skipped` | 不要 |

反映を取り消す操作は無い。書いた仕様や遷移を消しても、印は残る。

| 入力・状況 | 期待結果 |
|---|---|
| `[0, 1]` のうち、1 が別の project の画面を指す | 207。`applied` に 0、`failed` に 1 と `to_layout_not_in_project` |
| 反映した 0 をもう一度送る | 200。`applied` は空、`skipped` は `[0]` |
