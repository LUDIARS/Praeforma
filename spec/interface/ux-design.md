---
title: シナリオ・目指す価値・データ設計・制約・ビジュアルの API
type: interface
service: praeforma
domain: spec-authoring
status: current
---

# シナリオ・目指す価値・データ設計・制約・ビジュアルの API

体験の設計を書き、LLM と Anatomia に境界の案や根拠を出させ、人が決めるまでの API を定める。機能の要件は
[ux-core-design.md](../feature/ux-core-design.md)、[scenario-experience.md](../feature/scenario-experience.md)、
[ux-definition-todos.md](../feature/ux-definition-todos.md)、[project-ux-goal.md](../feature/project-ux-goal.md)、
[data-design.md](../feature/data-design.md)、[project-constraints.md](../feature/project-constraints.md)、
[project-visuals.md](../feature/project-visuals.md) にある。

各節に書いていない項目とエラーは [共通の決まり](api/README.md) に従う。口の `…` は `/api/projects/{pid}` を指す。
実装は `native/src/pf/routes/` の `ux_design.cpp`、`definition_todos.cpp`、`design_core.cpp`、`data_design.cpp`、
`layout_analysis.cpp` と、`native/src/pf/areas/a05_studio/evidence.cpp`。

**境界の案と画像の候補は案であり、人が決めるまで設計は変わらない。** 決めるのは
[`ux.boundary.decide`](#uxboundarydecide) と [`ux.canvas.image.apply`](#uxcanvasimageapply) で、どちらも人の操作で呼ぶ。

共通の決まりと違う点:

- `ux.*` のうち `…/ux-design` の下の 14 本は、消した project でも読み書きできる。404 `project_not_found` を返さない。
- 要求の本文に知らない項目があると、その API の 400 で拒否する。
- 本文の上限を書いていない API は、全体の 16 MiB だけが効く。
- `audit_log` に残さない書き込みがある。その API の「副作用」に書く。

この領域で繰り返し使う形:

- シナリオ: `id, projectId, name, actor, category ("gameplay" か "expression"), experience, visualDirection, context, goal, successOutcome, sourceProjectKey (null 可), sourceRefs[], status ("draft" か "reviewed"), revision, createdBy, createdAt, updatedAt`
- ユースケース: `id, scenarioId, title, userIntent, trigger, preconditions[], successOutcome, failureOutcomes[], interruptionRecovery, ordinal, revision, createdAt, updatedAt`
- キャンバス: `scenarioId, revision, frames[], elements[], transitions[], appliedImageAnalysisIds[], updatedBy, updatedAt`
- 境界の案: `id, analysisId, scenarioId, useCaseIds[], name, purpose, classification ("core"、"supporting"、"generic"), responsibilities[], businessRules[], inScope[], outOfScope[], collaborations[], assumptions[], unresolvedQuestions[], alternatives[], confidence (0〜100 の整数), rationale, existingDomainRefs[], status, revision, createdAt, updatedAt`。使わない `geniusAssessments` と `humanQuestions` も付く (いつも空)
- 根拠: `id, scenarioId, targetKind, targetId, kind, sourceProjectKey, sourceRevision, sourceRef, status, scenarioRevision, useCaseRevision, canvasRevision, payload, recordedBy, recordedAt, isStale`
- ビジュアル: `id, kind, label, note, featured, mimeType, byteSize, digest, revision, createdAt, updatedAt`

## ux.boundary.analyze

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、シナリオとユースケースから、責務と境界の案を LLM に作らせる |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner`、`planner`、`reviewer` のどれかの利用者の証明 |
| 副作用 | あり。[解析の行](#解析の行の状態)を一つと、案を 1〜12 件保存する。シナリオとユースケースは変えない |
| 使う相手 | `browser`。ほかのサービスからの呼び出しは見つからなかった |
| `waitMs` | 1000 |
| `timeoutMs` | 445000。受付 5 秒と、`after` でつながる単位の上限 (300 + 130 秒) に、終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `true`。案を保存する副作用がある。再起動で LLM の子プロセスは失われるので、途中の `proposals` は `failed` (`interrupted`) で終える |
| `cancel` | `cooperative`。Anatomia には取消を送り、LLM は子プロセスを止める |
| 同時に進める数 | シナリオごとに 1、サービス全体で 4 (今の口には対象ごとの上限が無く、LLM を使う口の全部で 4。超えると 429 `llm_busy`)。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project`、`scenario` | Id | 必須 | 登録済みの project と、そのシナリオ |
| `expectedRevision` | 整数 | 必須 | 1 以上。シナリオの今の `revision` |
| `useCases` | Id の配列 | 任意 | 1〜100 件。省くと、シナリオのすべて。今は件数の上限が無いので、省いたときも 100 件までにする |
| `note` | 文字列 | 任意 | 8000 字まで |

### チェーンの形

```text
ux-boundary-analysis
├─ existing-domains                      Anatomia の既存ドメイン (呼び出し。下は Anatomia が足す)
└─ proposals      after existing-domains 境界の案を作って保存する (LLM。採否は決めない)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `existing-domains` | - | 必須 | `knowledgeHead:文字列か null, domains:整数` | [Anatomia の共通の理由](api/README.md#チェーンの-api)。残る副作用は `none` | `An` の既存ドメインの読み取り (今は `GET /api/projects/{repo}/domain-organization`。操作の名前は相手の定義に従う) | 計っていない。上限 300 秒 (今は 15 秒。内容が変わっていると、Anatomia で解析が走る) |
| `proposals` | `existing-domains` | 必須 | `proposals:{ id:Id, name:文字列, classification:文字列, confidence:整数, useCases:整数 }[] (12 件まで)` | [LLM の共通の理由](api/README.md#チェーンの-api)。案の名前が重なる、無いユースケースやドメインを指すときも `llm-bad-output`。`analysis-stale` (再試行不可。待つ間にシナリオかユースケースが変わった)。残る副作用は `none` | 自分 (`claude` の子プロセス) | 計っていない。上限 120 秒 + 後始末と保存 10 秒 |

- 深さは自分の分で 2。単位の数は最大 18 (根 1、Anatomia に渡す 16、`proposals` 1)。必ず作る単位は 3 つなので、渡された
  `call` の深さが 7 を超えるか、`unitLimit` が 3 より小さければ `CHAIN_LIMIT_EXCEEDED` で拒否する。
  `unitLimit` が 18 に足りなければ、Anatomia に渡す数を減らす。
- 並列に進む自分の単位は無い。
- `existing-domains` の結果は、件数の表示にだけ使う。`proposals` の結果は採否を決める前の案で、設計として扱わない。
- 案の全文は長くなるので、`result` には要約だけを入れる。全文は [`ux.workspace.read`](#uxworkspaceread) で読む。
- Anatomia と LLM を待つ間は、DB の接続を持たない。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。

| 項目 | 型 | 内容 |
|---|---|---|
| `analysis` | Id | 保存した解析の行 |
| `proposals` | Id[] | 保存した案。1〜12 件 |
| `knowledgeHead` | 文字列か null | 照らし合わせた Anatomia の知識の番号 |

要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) と、チェーンの仕様の code を使う。シナリオの番号が違えば
`PF_CONFLICT`、ユースケースが一つも無い、無いユースケースを指す、要求の形が違うときは `PF_INVALID_ARGUMENT`。
根の失敗は `child-failed`。

### 状態と受け入れケース

受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

#### 解析の行の状態

境界の解析 (`ux_analysis_runs`) と画像の解析 (`ux_image_analyses`) に共通の、業務の記録の状態。値は
`running`、`completed`、`error` の三つで、Praeforma だけが変える。

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| Ø | 解析の要求。番号が今と合う | 行を足し、相手を呼ぶ | `running` | チェーンの受付 (今は終わるまで答えない) | 同じ識別の要求は、今の封筒を返す |
| Ø | 解析の要求。番号が違う、対象が無い | 無し | 変更なし | `PF_CONFLICT`、`PF_NOT_FOUND`、`PF_INVALID_ARGUMENT` | 読み直して出し直す |
| `running` | 相手が答え、案が形に合う | 案と行を、一つのトランザクションで書く | `completed` | 成功 | 不要 |
| `running` | 失敗、期限、取消 | `errorCode` に理由を書く。案は足さない | `error` | 失敗の理由 | 新しい要求で、行が別にできる |
| `running` | Praeforma の停止。処理を待ってから終わる | 相手を打ち切り、`errorCode` を書く | `error` | 接続が切れる | 新しい要求で出し直す |
| `running` | Praeforma が途中で落ちる、DB の接続が切れる | **今は何も書かれず、`running` のまま残り続ける。** チェーンでは、起動の時に `interrupted` で閉じる | `error` (今は変更なし) | 接続が切れる | `running` の行は待たずに、新しい要求で出し直す |
| `completed` | 画像の候補の取り込み | 行は変えない。キャンバスに解析の番号を残す | 変更なし | [`ux.canvas.image.apply`](#uxcanvasimageapply) | 二度目は 409 |
| `completed`、`error` | 新しい解析の要求 | 前の行は変えない | 変更なし | 別の行ができる | 不要 |

| 入力・状況 | 期待結果 |
|---|---|
| 代役の Anatomia と LLM が 1 秒以内に答える | `succeeded` の応答一つ。push は無い |
| LLM に 30 秒かかる | 1 秒で `pending`。`proposals` の結果と根の `succeeded` が push で届く。案は `pending` の状態で読める |
| Anatomia が止まっている | `existing-domains` は `anatomia-unreachable` で `failed`、`proposals` は `skipped`、根は `failed`。LLM は呼ばず、案は増えない |
| LLM が 120 秒で終わらない | `proposals` は `failed` (`llm-timed-out`)、根は `failed`。解析の行は `error` |
| LLM を待つ間に、使ったユースケースを直す | `proposals` は `analysis-stale` で `failed`。案は増えない |
| 同じシナリオで二つ目を出す | `CHAIN_BUSY`。一つ目は続く |
| LLM の途中で Praeforma が落ちて、起動し直す | `ReadChain` は `interrupted` の `failed` を返す。解析の行は `error` |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/ux-design/scenarios/{scenarioId}/analysis`。本文は `expected_revision`、`use_case_ids` (100 件まで)、`note`、`visibility` (`public` か `sensitive`。既定 `sensitive`。受け付けて記録するが、使わない)。LLM が終わるまで答えず、201 `{ analysis, proposals }` で案の全文を返す |
| 今のエラー | 400 `bad_body`、`unknown_or_empty_use_case_selection`、`bad_anatomia_repo`、404 `ux_scenario_not_found`、409 `ux_scenario_revision_conflict`、`anatomia_repo_unset`、`ux_analysis_stale`、429 `llm_busy`、`anatomia_busy`、502 `anatomia_unreachable`、`anatomia_upstream_failed`、`anatomia_bad_payload`、`llm_failed`、`llm_output_too_large`、`llm_no_json`、`llm_bad_json`、`llm_boundary_reference_mismatch`、`ux_analysis_failed`、503 `anatomia_unconfigured`、`llm_unavailable`、`llm_spawn_failed`、504 `llm_timeout` |
| 今の相手 | 画面 (`web/src/pages/UxCoreDesignPage.tsx`)。Node 版を前に置く構成では、Node 版の転送が 145 秒まで待つ (`server/src/lib/native-routes/core.ts`) |
| 変わること | 1 秒で答えが返り、502 と 504 が無くなる。応答は案の番号と要約になり、全文は別に読む。`visibility` は無くす |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## ux.canvas.image.analyze

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、画像を LLM に読ませ、キャンバスに足せる画面の候補を作らせる |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner`、`planner`、`designer` のどれかの利用者の証明 |
| 副作用 | あり。[解析の行](#解析の行の状態)を一つ保存し、候補を入れる。キャンバスは変えない。画像は保存しない。`audit_log` には残さない |
| 使う相手 | `browser`。ほかのサービスからの呼び出しは見つからなかった |
| `waitMs` | 1000 |
| `timeoutMs` | 145000。受付 5 秒、LLM の単位の上限 130 秒、終わりの記録 10 秒 |
| `retainMs` | 3600000 |
| `durable` | `true`。再起動の扱いは [`ux.boundary.analyze`](#uxboundaryanalyze) と同じ |
| `cancel` | `cooperative`。LLM の子プロセスを止める |
| 同時に進める数 | シナリオごとに 1、サービス全体で 2 (今の口には対象ごとの上限が無く、LLM を使う口の全部で 4。超えると 429 `llm_busy`)。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project`、`scenario` | Id | 必須 | 登録済みの project と、そのシナリオ |
| `expectedCanvasRevision` | 整数 | 必須 | 0 以上。キャンバスの今の `revision` |
| `image` | bytes | 必須 | 1 バイト〜10 MiB。先頭の印が `mediaType` と合うこと |
| `mediaType` | 文字列 | 必須 | `image/png`、`image/jpeg`、`image/webp` |

transport は、フレームの長さの上限がまだ決まっていない。10 MiB の画像が収まらない上限になったら、画像を先に置いて番号で渡す
形に変える。

### チェーンの形

```text
ux-canvas-image-analysis
└─ layout                 画像から画面の候補を返す (LLM。キャンバスには足さない)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `layout` | - | 必須 | `candidates:{ id:文字列, label:文字列, confidence:0〜1 の数, elements:整数, notes:整数 }[] (1〜8 件)` | [LLM の共通の理由](api/README.md#チェーンの-api)。要素が無い画面や要素を指すときも `llm-bad-output`。残る副作用は `none` | 自分 (`claude` の子プロセス) | 計っていない。上限 120 秒 + 後始末と保存 10 秒 |

- 深さは 2、単位の数は 2。渡された `call` の深さが 7 を超えるか、`unitLimit` が 2 より小さければ `CHAIN_LIMIT_EXCEEDED`。
- 候補の本体は、一つに要素が 500 個まで入るので、`result` には要約だけを入れる。
- 候補は取り込む前の案である。取り込むまでキャンバスは変わらない。
- LLM を待つ間は、DB の接続を持たない。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。`analysis:Id, fingerprint:文字列 (sha256: と画像のハッシュ), candidates:整数`。

候補の本体を番号で読む口は、今は無い。`GET …/ux-design/scenarios/{scenarioId}/canvas/image-analysis/{analysisId}` を足す
(実装の単位)。これが無いと、応答を受け取れなかった解析の候補は、保存されていても使えない。

画像の種類、大きさ、先頭の印が値域に合わなければ、受け付ける前に `PF_INVALID_ARGUMENT` で拒否する。キャンバスの番号が違えば
`PF_CONFLICT`。根の失敗は `child-failed`。

### 状態と受け入れケース

行の状態は [解析の行の状態](#解析の行の状態)、受付から期限までは
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| 代役の LLM が 1 秒以内に、候補を 2 件答える | `succeeded` の応答一つ。候補は 2 件。キャンバスは変わらない |
| LLM に 40 秒かかる | 1 秒で `pending`。候補の要約と根の `succeeded` が push で届く |
| LLM が、無い画面を指す要素を返す | `layout` は `llm-bad-output` で `failed`、根は `failed`。解析の行は `error` |
| JPEG を `image/png` として送る | `PF_INVALID_ARGUMENT`。LLM は呼ばず、行もできない |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/ux-design/scenarios/{scenarioId}/canvas/image-analysis`。`multipart/form-data` で `image` (ファイル) と `expected_canvas_revision` を送る。全体は 11 MiB、画像は 10 MiB まで。LLM が終わるまで答えず、201 `{ analysis, candidates }` を返す。`candidates` は `analysis.candidates` と同じ物で、二重に入る |
| 今のエラー | 400 `expected_canvas_revision_required`、`image_required`、404 `ux_scenario_not_found`、`ux_canvas_not_found`、409 `ux_canvas_revision_conflict`、413 `image_request_too_large`、429 `llm_busy`。次は行を作った後に分かり、行が `error` で残る: 400 `unsupported_image_type`、`image_size_out_of_range` (空の画像)、`image_signature_mismatch`、502 `llm_failed`、`llm_bad_json`、`llm_output_too_large` (5 MiB)、`llm_bad_image_layout`、`image_analysis_failed`、503 `llm_unavailable`、`llm_spawn_failed`、504 `llm_timeout` |
| 今の相手 | 画面 (`web/src/pages/UxCoreDesignPage.tsx`)。Node 版を前に置く構成では、Node 版の転送が 130 秒まで待つ |
| 変わること | 1 秒で答えが返る。画像の誤りは、行を作る前に拒否する。候補の本体は、番号で読む |
| 並べて動かす間 | 画面を新しい口に替え、候補を読む口を足すまで今の口を残す。消すのは、人が許した後 |

## ux.evidence.anatomia.capture

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、境界の案に関わるコードを Anatomia から取り、根拠として保存する |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner`、`planner`、`reviewer` のどれかの利用者の証明 |
| 副作用 | あり。根拠を一つ保存する。案の状態は変えない。`audit_log` には残さない |
| 使う相手 | `browser`。ほかのサービスからの呼び出しは見つからなかった |
| `waitMs` | 1000 |
| `timeoutMs` | 320000。受付 5 秒と、`after` でつながる単位の上限 (300 + 5 秒) に、終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `true`。根拠を保存する副作用がある。再起動の後は、保存していなければ `failed` (`interrupted`) で終える |
| `cancel` | `cooperative`。Anatomia に取消を送る |
| 同時に進める数 | 案ごとに 1、サービス全体で 4 (今の口は、Anatomia を読む口の全部で 16。超えると 429 `anatomia_busy`)。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project`、`scenario`、`proposal` | Id | 必須 | 登録済みの project と、そのシナリオの案 |
| `expectedProposalRevision` | 整数 | 必須 | 1 以上 |
| `query` | 文字列 | 必須 | 1〜8000 字 (前後の空白は除く)。文字と数字と `_` の続きのうち、2 文字以上の物を検索語にする |

### チェーンの形

```text
ux-anatomia-evidence
├─ related-code                         関わるコードを返す (Anatomia の呼び出し。下は Anatomia が足す)
└─ evidence       after related-code    根拠を保存する
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `related-code` | - | 必須 | `knowledgeHead:文字列か null, nodes:整数 (300 まで), edges:整数, summary:文字列` | [Anatomia の共通の理由](api/README.md#チェーンの-api)。残る副作用は `none` | `An`。ドメイン名と検索語で絞ったコードを返す操作が要る (今は無い) | 計っていない。上限 300 秒 |
| `evidence` | `related-code` | 必須 | `evidence:Id, status:"candidate" か "missing"` | `already-recorded` (再試行不可。同じ内容の根拠がある)。残る副作用は `none` | 自分 | DB の書き込み。上限 5 秒 |

- 今は Anatomia から三つ (`/api/graph`、`domain-view`、`domain-organization`) を順に読み、Praeforma で 300 件に絞る。
  グラフは project の全体で 128 MiB まで受けるので、そのままではチェーンの結果に載らない。絞る処理を Anatomia に移せば、
  コードと `knowledgeHead` が同じ時点の物になる。移すまで、この単位の中で今の三つを読んでよい。
- 深さは自分の分で 2。単位の数は最大 18 (根 1、Anatomia に渡す 16、`evidence` 1)。必ず作る単位は 3 つなので、渡された
  `call` の深さが 7 を超えるか、`unitLimit` が 3 より小さければ `CHAIN_LIMIT_EXCEEDED`。
- 関わるコードが一つも無くても成功とし、`status` を `missing` にする。
- `status` の `candidate` は「それらしいコードがある」という印で、実装済みの確認ではない。
- Anatomia を待つ間は、DB の接続を持たない (今もそうしている)。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。`evidence:Id, status, nodes:整数`。全文は [`ux.workspace.read`](#uxworkspaceread) で読む。
案の番号が違えば `PF_CONFLICT`。根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は無い。根拠は足すだけで、変えも消しもしない。受付から期限までは
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| Anatomia が 1 秒以内に答える | `succeeded` の応答一つ。根拠が一つ増える |
| Anatomia で解析が走り、20 秒かかる | 1 秒で `pending`。二つの単位の結果と根の `succeeded` が push で届く |
| Anatomia が止まっている | `related-code` は `anatomia-unreachable` で `failed`、`evidence` は `skipped`、根は `failed`。根拠は増えない |
| 同じ案、同じ検索語で、コードが変わっていない | `evidence` は `already-recorded` で `failed`。前の根拠は残る |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/ux-design/scenarios/{scenarioId}/proposals/{proposalId}/anatomia-evidence`。本文は `{ expectedProposalRevision, query }`。Anatomia の三つの読み取り (それぞれ 15 秒まで) が終わるまで答えず、201 `{ evidence }` を返す。`payload` は `{ graph, knowledgeHead, sourceFreshness: "captured" }` |
| 今のエラー | 400 `bad_body`、`bad_anatomia_repo`、404 `ux_scenario_not_found`、`ux_boundary_proposal_not_found`、409 `ux_boundary_proposal_revision_conflict`、`anatomia_repo_unset`、`ux_evidence_already_recorded`、429 `anatomia_busy`、502 `anatomia_unreachable` (時間切れも)、`anatomia_upstream_failed` (Anatomia に登録が無い 404 も)、`anatomia_bad_payload`、503 `anatomia_unconfigured` |
| 今の相手 | 画面 (`web/src/pages/UxCoreDesignPage.tsx`)。Node 版の転送は 55 秒まで待つ |
| 変わること | 1 秒で答えが返る。Anatomia の待ちの上限が、合計 45 秒から 300 秒になる。登録が無いことと、届かないことが区別できる |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## ux.scenario.list

| 項目 | 内容 |
|---|---|
| 目的 | project のシナリオを、更新の新しい順に読む |
| 口 | `GET …/ux-design/scenarios` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

応答は `{ items }` で、シナリオの全文をすべて返す。件数の上限もページの指定も無い。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| シナリオが無い | `items` は空 |
| 古いシナリオを直した後 | 直したシナリオが先頭に来る |

## ux.scenario.create

| 項目 | 内容 |
|---|---|
| 目的 | シナリオと、空のキャンバスを作る |
| 口 | `POST …/ux-design/scenarios` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | シナリオとキャンバスを、一つのトランザクションで足す |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `name` | 文字列 | 必須 | 1〜200 字 (前後の空白は除く)。project の中で重ならない |
| `actor` | 文字列 | 必須 | 1〜500 字 (同上) |
| `experience`、`goal`、`successOutcome` | 文字列 | 必須 | 1〜4000 字 (同上) |
| `category` | 文字列 | 任意 | `gameplay` (既定)、`expression` |
| `visualDirection` | 文字列 | 任意 | 16000 字まで。`category` が `expression` なら、空白だけは不可 |
| `context` | 文字列 | 任意 | 4000 字まで |
| `sourceProjectKey` | 文字列か null | 任意 | 1〜100 字 |
| `sourceRefs` | 文字列の配列 | 任意 | 50 件まで。一つは 1〜2000 字 |

応答は 201 `{ scenario }`。`revision` は 1、`status` は `draft`、キャンバスの `revision` も 1 になる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `scenario_visual_direction_required` | `expression` で `visualDirection` が空 | 不可 | 指示を書く |
| 409 | `already_exists` | **同じ名前のシナリオがある** | 不可 | 一覧を読み、名前を変える |

| 入力・状況 | 期待結果 |
|---|---|
| 必須の項目だけを送る | 201。続けて全体を読むと、キャンバスは空 |
| 同じ要求を二度送る | 二度目は 409 `already_exists`。シナリオは一つのまま |

## ux.scenario.update

| 項目 | 内容 |
|---|---|
| 目的 | シナリオの本文か、確認済みの印を直す |
| 口 | `PATCH …/ux-design/scenarios/{scenarioId}` |
| 認可 | `owner`、`planner`、`designer`。`status` を送るときは `owner` と `planner` だけ |
| 副作用 | シナリオを書き、`revision` を 1 上げる。前の版への解析と根拠は、今の物でなくなる |
| 使う相手 | `browser` |

要求は [`ux.scenario.create`](#uxscenariocreate) の項目 (すべて任意。送らなければ変えない) に、次を足した物。

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `expectedRevision` | 整数 | 必須 | 1 以上 |
| `status` | 文字列 | 任意 | `draft`、`reviewed` |

応答は `{ scenario }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `scenario_experience_required`、`scenario_visual_direction_required` | 直した後の全体で、体験が空、または `expression` で指示が空 | 不可 | 足りない項目も送る |
| 403 | `ux_scenario_status_requires_review_role` | `designer` が `status` を送った | 不可 | `owner` か `planner` に頼む |
| 404 | `ux_scenario_not_found` | シナリオが無い、別の project の物 | 不可 | 一覧を読み直す |
| 409 | `ux_scenario_revision_conflict` | 番号が違う | 不可 | 読み直して出し直す |
| 409 | `already_exists` | ほかのシナリオと同じ名前にした | 不可 | 名前を変える |

### シナリオの状態

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| Ø | 作成 | シナリオとキャンバスを足す | `draft` | 201 | 二度目は 409 `already_exists` (名前の重なり) |
| `draft` | `status: "reviewed"`。`owner` か `planner`、番号が合う | 印と番号を書く | `reviewed` | `{ scenario }` | 二度目は 409 |
| `reviewed` | `status: "draft"`。同上 | 印と番号を書く | `draft` | `{ scenario }` | 二度目は 409 |
| `draft`、`reviewed` | `status` を送らない更新。番号が合う | 本文と番号を書く | **変更なし。確認済みの後に本文を直しても `reviewed` のまま** | `{ scenario }` | 二度目は 409 |
| `draft`、`reviewed` | 番号が違う | 無し | 変更なし | 409 | 読み直して出し直す |

シナリオを消す操作は無い。

| 入力・状況 | 期待結果 |
|---|---|
| `goal` だけを正しい番号で送る | `goal` だけが変わり、`revision` が 1 上がる |
| 古い番号で送る | 409。何も変わらない |

## ux.workspace.read

| 項目 | 内容 |
|---|---|
| 目的 | シナリオ一つの、本文、ユースケース、キャンバス、最後の解析、案、判断、根拠をまとめて読む |
| 口 | `GET …/ux-design/scenarios/{scenarioId}/workspace` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser`、`Au` (根拠を送る前に、番号を読む) |

応答は `{ workspace }` で、中は次のとおり。どの一覧にも件数の上限が無い。

| 項目 | 内容 |
|---|---|
| `scenario`、`canvas` | 今の一つ |
| `useCases` | `ordinal` の順 |
| `latestAnalysis` | いちばん新しい [解析の行](#解析の行の状態)か null。`running` のまま残った行も出る |
| `proposals` | 案のすべてを新しい順に。`status` は最後の判断から決める。`isCurrent` は、解析の後にシナリオと、使ったユースケースが変わっていなければ真 |
| `decisions` | 判断のすべてを新しい順に |
| `evidence` | 根拠のすべてを新しい順に。`isStale` は、シナリオ、対象のユースケース、記録したキャンバスの番号が今と違うか、キャンバスが参照するシーンが変わった、消えたときに真 |

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `ux_scenario_not_found`、`ux_canvas_not_found` | 対象が無い、別の project の物 | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 根拠を登録した後にシナリオを直す | その根拠の `isStale` が真、案の `isCurrent` が偽になる |
| 解析を一度もしていない | `latestAnalysis` は null、`proposals` は空 |

## ux.use-case.create

| 項目 | 内容 |
|---|---|
| 目的 | シナリオにユースケースを一つ足す |
| 口 | `POST …/ux-design/scenarios/{scenarioId}/use-cases` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | ユースケースを足す。シナリオの `revision` は変わらない |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `title` | 文字列 | 必須 | 1〜200 字 (前後の空白は除く) |
| `userIntent`、`successOutcome` | 文字列 | 必須 | 1〜4000 字 (同上) |
| `trigger` | 文字列 | 必須 | 1〜2000 字 (同上) |
| `preconditions`、`failureOutcomes` | 文字列の配列 | 任意 | 100 件まで。一つは 1〜2000 字 |
| `interruptionRecovery` | 文字列 | 任意 | 4000 字まで |
| `ordinal` | 整数 | 任意 | 0 以上 (既定 0)。2147483647 を超えると 400 `invalid_value` になる |

応答は 201 `{ use_case }`。更新の応答の `useCase` とは、名前が違う。同じ要求を二度送ると、二つできる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `ux_scenario_not_found` | シナリオが無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 必須の項目だけを送る | 201。`revision` は 1、配列は空 |
| `title` が空白だけ | 400 `bad_body` |

## ux.use-case.update

| 項目 | 内容 |
|---|---|
| 目的 | ユースケースを直す |
| 口 | `PATCH …/ux-design/scenarios/{scenarioId}/use-cases/{useCaseId}` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | ユースケースを書き、`revision` を 1 上げる。それを使った案と根拠は、今の物でなくなる |
| 使う相手 | `browser` |

要求は [`ux.use-case.create`](#uxuse-casecreate) の項目 (すべて任意) と、`expectedRevision` (必須、1 以上の整数)。
応答は `{ useCase }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `ux_scenario_not_found` | シナリオが無い | 不可 | 一覧を読み直す |
| 409 | `ux_use_case_revision_conflict` | 番号が違う、**またはユースケースが無い** | 不可 | 全体を読み直す |

ユースケースを消す操作は無い。

| 入力・状況 | 期待結果 |
|---|---|
| `title` だけを正しい番号で送る | `title` だけが変わり、`revision` が 1 上がる |
| 別のシナリオのユースケースを指す | 409。何も変わらない |

## ux.canvas.replace

| 項目 | 内容 |
|---|---|
| 目的 | シナリオのキャンバス (画面、部品、遷移) を差し替える |
| 口 | `PUT …/ux-design/scenarios/{scenarioId}/canvas` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | キャンバスの全体を書き、`revision` を 1 上げる。`audit_log` には残さない |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `expected_revision` | 整数 | 必須 | 0 以上 |
| `frames` | 配列 | 必須 | 200 件まで。`id` (1〜120 字)、`name` (1〜200)、`description` (4000 まで)、`states` (50 件まで。`id`、`name`、`condition` 1000 まで、`content` 4000 まで)、`x`、`y`、`width`、`height`、`viewport { width, height }`、`device?` (`unspecified`、`desktop`、`mobile`)、`scene_ref? { layout_id, frame_id, revision? }` |
| `elements` | 配列 | 必須 | 5000 件まで。`id`、`frame_id`、`kind` (`box`、`text`、`button`、`input`、`image`、`list`)、`label` (1〜300)、`x`、`y`、`width`、`height`、`sample_text` (null か 2000 まで)、`dynamic` (null か `{ enabled, source, update_condition }`)、`follow` (null か `{ target_element_id, condition }`) |
| `transitions` | 配列 | 必須 | 2000 件まで。`id`、`from { frame_id, element_id (null 可) }`、`to_frame_id`、`trigger` (1〜1000)、`label` (1000 まで) |

`x` と `y` は -100000〜100000、`width` と `height` は 0 より大きく 100000 以下。ID は種類ごとに重ならず、指す先が同じ
キャンバスにあり、`follow` は同じ画面の中で輪にならないこと。

応答は `{ canvas }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 値域か参照の決まりに合わない。理由は `detail.formErrors` (`duplicate_frame_id`、`follow_cycle:…` など) | 不可 | 要求を直す |
| 400 | `scenario_scene_not_in_project` | `scene_ref` が、この project に無いシーンを指す。消したシーンは指してよい | 不可 | シーンを読み直す |
| 404 | `ux_scenario_not_found` | シナリオが無い | 不可 | 一覧を読み直す |
| 409 | `ux_canvas_revision_conflict` | 番号が違う | 不可 | 読み直して出し直す |

| 入力・状況 | 期待結果 |
|---|---|
| 画面を一つ減らして送る | その画面が消え、`revision` が 1 上がる |
| 二つの部品が互いを `follow` する | 400 `bad_body`。何も変わらない |

## ux.canvas.image.apply

| 項目 | 内容 |
|---|---|
| 目的 | 人が選んだ画像の候補を、新しい画面としてキャンバスに足す |
| 口 | `POST …/ux-design/scenarios/{scenarioId}/canvas/image-analysis/{analysisId}/apply` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | キャンバスに画面と部品を足し、解析の番号を残して、`revision` を 1 上げる。今ある画面は変えない。`audit_log` には残さない |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `expected_canvas_revision` | 整数 | 必須 | 0 以上 |
| `candidate_ids` | 文字列の配列 | 必須 | 1〜8 件。重ならない |

足す画面の `id` は `image-{analysisId}-{番号}`、部品の `id` は新しい ULID になる。応答は `{ canvas }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う、足した後のキャンバスが値域を超える | 不可 | 要求を直すか、画面を減らす |
| 400 | `duplicate_image_candidate`、`unknown_image_candidate` | 候補が重なる、解析に無い | 不可 | 候補を選び直す |
| 404 | `ux_scenario_not_found`、`ux_canvas_not_found` | 対象が無い | 不可 | 一覧を読み直す |
| 404 | `ux_image_analysis_not_ready` | 解析が無い、まだ終わっていない、失敗している | 不可 | 解析し直す |
| 409 | `ux_canvas_revision_conflict` | 要求の番号が今と違う | 不可 | 読み直す |
| 409 | `ux_image_analysis_stale` | 解析の後にキャンバスが変わった。同じ解析を二度取り込んだときも、先にこれになる | 不可 | 解析し直す |

使う候補は、一度の取り込みでまとめて選ぶ。取り込むと番号が進むので、残りの候補は後から足せない。
コードには 409 `ux_image_analysis_already_applied` と 502 `image_candidate_reference_invalid` もあるが、前の検査で止まるので、
今は返らない。

| 入力・状況 | 期待結果 |
|---|---|
| 2 件の候補のうち 1 件を選ぶ | 画面が一つ増える。元の画面はそのまま |
| 解析の後にキャンバスを保存してから取り込む | 409 `ux_image_analysis_stale`。何も変わらない |

## ux.boundary.decide

| 項目 | 内容 |
|---|---|
| 目的 | 人が境界の案の採否を決め、理由と、決めた境界を記録する |
| 口 | `POST …/ux-design/scenarios/{scenarioId}/proposals/{proposalId}/decisions` |
| 認可 | `owner`、`planner`、`reviewer` |
| 副作用 | 判断を一つ足す。案の行は変えない |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `action` | 文字列 | 必須 | `accept`、`reject`、`revise`、`split`、`merge` |
| `expected_proposal_revision` | 整数 | 必須 | 1 以上 |
| `rationale` | 文字列 | 必須 | 1〜8000 字 |
| `result_boundaries` | 配列 | `reject` 以外で必須 | 1〜20 件。`reject` では空。`name` (1〜200、重ならない)、`responsibility` (1〜4000)、`classification?` (省くと案の分類)、`in_scope`、`out_of_scope`、`rules`、`ubiquitous_language`、`interactions` (それぞれ 100 件まで、一つは 1〜2000 字)、`use_case_ids` (100 件まで。解析に使った物だけ) |

応答は 201 `{ decision, proposal }`。`proposal.status` は、この判断を当てた後の値。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `decision_boundary_reference_mismatch` | 境界の名前が重なる、解析に無いユースケースを指す | 不可 | 境界を直す |
| 404 | `ux_scenario_not_found`、`ux_boundary_proposal_not_found` | 対象が無い | 不可 | 読み直す |
| 409 | `ux_boundary_proposal_revision_conflict` | 案の番号が違う | 不可 | 読み直す |
| 409 | `ux_analysis_stale` | 解析の後に、シナリオか、使ったユースケースが変わった | 不可 | 解析し直す |
| 409 | `ux_boundary_already_decided` | この案は決め終わっている | 不可 | 決め直すなら、解析し直す |

### 境界の案の状態

案の行の `status` は `pending` のまま変わらない。読むときに、最後の判断から決める。

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| `pending` | `reject`。案が今の物 | 判断を足す | `rejected` | 201 | 二度目は 409 |
| `pending` | それ以外の判断。決めた境界に `core` がある | 判断を足す | `accepted` | 201 | 二度目は 409 |
| `pending` | それ以外の判断。`core` が無い | 判断を足す | `externalized` (Anatomia で管理する候補) | 201 | 二度目は 409 |
| `pending` | 案が今の物でない | 無し | 変更なし | 409 `ux_analysis_stale` | 解析し直す |
| `accepted`、`rejected`、`externalized` | 判断 | 無し | 変更なし | 409 `ux_boundary_already_decided` (案が古ければ `ux_analysis_stale`) | 決め直す操作は無い |

| 入力・状況 | 期待結果 |
|---|---|
| `core` の案を、そのまま `accept` する | 201。`proposal.status` は `accepted` |
| 同じ案を二度決める | 二度目は 409 `ux_boundary_already_decided`。最初の判断が残る |

## ux.evidence.create

| 項目 | 内容 |
|---|---|
| 目的 | シナリオ、ユースケース、案のどれかに、実装やテストの根拠を付ける |
| 口 | `POST …/ux-design/scenarios/{scenarioId}/evidence` |
| 認可 | `owner`、`planner`、`reviewer` |
| 副作用 | 根拠を一つ足す。`audit_log` には残さない |
| 使う相手 | `browser`、`Au` (テストの結果。`kind` は `test`) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `targetKind` | 文字列 | 必須 | `scenario`、`use_case`、`proposal` |
| `targetId` | 文字列 | 必須 | このシナリオか、その中の物の ID |
| `kind` | 文字列 | 必須 | `implementation`、`test`、`anatomia`、`manual` |
| `sourceProjectKey` | 文字列 | 必須 | 1〜100 字 |
| `sourceRevision` | 文字列 | 必須 | 1〜500 字 |
| `sourceRef` | 文字列 | 必須 | 1〜2000 字 |
| `status` | 文字列 | 必須 | 1〜100 字。決まった値は無い |
| `expectedScenarioRevision` | 整数 | 必須 | 1 以上 |
| `expectedUseCaseRevision` | 整数か null | `use_case` で必須 | 1 以上 |
| `expectedCanvasRevision` | 整数か null | 任意 | 0 以上。送ったときだけ、キャンバスの番号を根拠に残す |
| `payload` | object | 任意 | 中身と大きさの決まりは無い |

`(シナリオ, targetKind, targetId, kind, sourceProjectKey, sourceRevision, sourceRef)` が同じ根拠は、一つだけ持てる。
応答は 201 `{ evidence }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `evidence_target_mismatch` | 対象が、このシナリオに無い | 不可 | 全体を読み直す |
| 404 | `ux_scenario_not_found`、`ux_canvas_not_found` | 対象が無い | 不可 | 一覧を読み直す |
| 409 | `ux_scenario_revision_conflict`、`ux_use_case_revision_conflict`、`ux_canvas_revision_conflict` | 番号が違う、`use_case` で番号を送っていない | 不可 | 読み直して出し直す |
| 409 | `ux_evidence_already_recorded` | 同じ根拠がある。前の根拠の ID は返さない | 不可 | 全体を読み、登録済みなら終わり |

| 入力・状況 | 期待結果 |
|---|---|
| 応答を受け取れず、同じ要求を送り直す | 409 `ux_evidence_already_recorded`。根拠は一つ |
| 古い `expectedScenarioRevision` を送る | 409。根拠は増えない |

## ux.definition.todo.list

| 項目 | 内容 |
|---|---|
| 目的 | コアドメインとビジネスドメインのつながりで、足りない所を読む |
| 口 | `GET …/ux-design/definition-todos` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

応答は `{ items: { ref, kind ("missing-core"、"unclassified-domain"、"unlinked-business"、"empty-core"), name, domainId (null 可), evidence }[] }`。
並びと分類の意味は [ux-definition-todos.md](../feature/ux-definition-todos.md) にある。件数の上限もページの指定も無い。
固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| ドメインが一つも無い | `missing-core` が 1 件 |
| ビジネスドメインをコアに属させた後 | その `unlinked-business` が消える |

## ux.goal.read

| 項目 | 内容 |
|---|---|
| 目的 | project の目指す価値、体験、ゴールの文章を読む |
| 口 | `GET …/ux-goal` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser`、`Cc` (文章を作るときの材料。取れなければ、無しで進める) |

応答は `{ definition: { experience, design, goal, story, emotions, catchcopy, catchcopyOrigin (空、"human"、"ai"), target, revision } }`。
書いていない欄は空の文字列、`revision` は 0 から始まる。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 一度も保存していない project | すべて空、`revision` は 0 |
| 消した project | 404 `project_not_found` |

## ux.goal.update

| 項目 | 内容 |
|---|---|
| 目的 | 目指す価値、体験、ゴールの文章を保存する |
| 口 | `PUT …/ux-goal` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 文章を書き、`revision` を 1 上げる。企画概要書の自動更新を予約する |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `experience`、`design`、`goal` | 文字列 | 必須 | 20000 字まで。空でもよい |
| `story`、`emotions`、`target` | 文字列 | 任意 | 20000 字まで。省くと、前の値を残す |
| `catchcopy` | 文字列 | 任意 | 80 字まで、改行なし (前後の空白は除く)。省くと、前の値と出所を残す |
| `expectedRevision` | 整数 | 必須 | 0〜2147483646 |

`catchcopyOrigin` は送れない。文言が変われば `human`、空にすれば空、変わらなければ前のまま、とサーバが決める。
応答は `{ definition }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 409 | `ux_goal_revision_conflict` | 番号が違う。企画概要書の生成がキャッチコピーを埋めたときも、番号が進む | 不可 | 読み直して出し直す |

| 入力・状況 | 期待結果 |
|---|---|
| `catchcopy` を省いて `goal` だけを変える | `goal` が変わり、キャッチコピーと出所は残る |
| 二つの画面が同じ番号で保存する | 後の方は 409。先の文章が残る |

## data.design.read

| 項目 | 内容 |
|---|---|
| 目的 | project のデータ設計と、その確認事項を読む |
| 口 | `GET …/data-design` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

応答は `{ snapshot: { definition, revision, updatedAt }, canEdit, issues: { severity ("error" か "warning"), path, message }[] }`。
まだ保存していなければ、空の設計を `revision` 0、`updatedAt` null で返す。`canEdit` は `viewer` と `reviewer` で偽。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 500 | `data_design_invalid_storage` | 保存した設計が、今の形に合わない | 不可 | DB の行を直す |

| 入力・状況 | 期待結果 |
|---|---|
| 一度も保存していない | `datasets` は空。`issues` に「未定義」の `warning` が 1 件 |
| 保存先が未定の項目がある | 200。`issues` に `warning` が入る |

## data.design.replace

| 項目 | 内容 |
|---|---|
| 目的 | データ設計の全体を差し替える。設計を保存するだけで、DB の表は作らない |
| 口 | `PUT …/data-design` |
| 認可 | `owner`、`planner`、`designer`、`programmer` |
| 副作用 | 設計を書き、`revision` を 1 上げる |
| 使う相手 | `browser` |
| 要求の大きさ | 1 MiB |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `expectedRevision` | 整数 | 必須 | 0〜2147483646。初めて保存するときは 0 |
| `definition.schemaVersion` | 整数 | 必須 | 1 |
| `definition.datasets` | 配列 | 必須 | 100 件まで。`id` (UUID)、`name` (63 字まで)、`label` (200 まで)、`purpose` (4000 まで)、`kind` (`master`、`user`)、`authority` (500 まで)、`cardinality` (`per_user`、`collection`)、`fields` |
| `datasets[].fields` | 配列 | 必須 | 100 件まで。`id` (UUID)、`name` (63 まで)、`type` (`text`、`integer`、`bigint`、`decimal`、`boolean`、`date`、`timestamp`、`json`、`uuid`、`binary`)、`required`、`primaryKey`、`description` (4000 まで)、`referenceFieldId` (UUID か null)、`personalData`、`protection` (`undecided`、`required`、`not_required`)、`protectionNote`、`readAccess`、`writeAccess`、`retention` (それぞれ 4000 まで)、`storage` |
| `fields[].storage` | object | 必須 | `kind` ごとに形が違う。`unassigned`。`cernere_profile { field }`。`cernere_project { projectKey (63 まで), module (100 まで), column (63 まで) }`。`service_db`、`local`、`object_storage` は `{ location (500 まで) }` |

意味の決まり (個人属性の正本、予約の列名、参照の型など) は [data-design.md](../feature/data-design.md) にある。
応答は `data.design.read` と同じ形。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_data_design` | 形が違う (`detail` は `{ formErrors, fieldErrors }`)、または意味の決まりに反する `error` がある (`detail` は `{ issues }`) | 不可 | 設計を直す |
| 409 | `data_design_revision_conflict` | 番号が違う、初めての保存が同時に来た | 不可 | 読み直す |
| 413 | `payload_too_large` | 本文が 1 MiB を超える | 不可 | 設計を減らす |

| 入力・状況 | 期待結果 |
|---|---|
| 保存先が未定の項目だけの設計 | 200。`issues` に `warning` が入る |
| 個人属性を `service_db` に置く | 400。前の設計は変わらない |

## project.constraint.list

| 項目 | 内容 |
|---|---|
| 目的 | 企画、技術、運用で守る条件を読む |
| 口 | `GET …/constraints` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

応答は `{ canEdit, items: { id, kind, title, detail, revision, createdAt, updatedAt }[] }`。`planning`、`technical`、`other` の順に、
種類の中は作った順。登録の上限が 200 件なので、ページの指定は無い。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| `other` を先に、`planning` を後に作る | `planning` が先に並ぶ |
| `viewer` が読む | `canEdit` は偽 |

## project.constraint.create

| 項目 | 内容 |
|---|---|
| 目的 | 制約を一つ足す |
| 口 | `POST …/constraints` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 制約を足す。企画概要書の自動更新を予約する |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `kind` | 文字列 | 必須 | `planning`、`technical`、`other` |
| `title` | 文字列 | 必須 | 1〜80 字、改行なし (前後の空白は除く) |
| `detail` | 文字列 | 任意 | 4000 字まで (同上) |

応答は 201 `{ constraint }`。同じ要求を二度送ると、二つできる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_constraint` | 要求の形が違う | 不可 | 要求を直す |
| 422 | `constraint_limit_reached` | 200 件ある | 不可 | 使わない制約を消す |

| 入力・状況 | 期待結果 |
|---|---|
| `detail` を省く | 201。`detail` は空 |
| `title` の途中に改行がある | 400 `invalid_constraint` |

## project.constraint.update

| 項目 | 内容 |
|---|---|
| 目的 | 制約を直す |
| 口 | `PUT …/constraints/{id}` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 制約を書き、`revision` を 1 上げる。企画概要書の自動更新を予約する |
| 使う相手 | `browser` |

要求は [`project.constraint.create`](#projectconstraintcreate) の項目と、`expectedRevision` (必須、1〜2147483646)。
**`detail` を省くと空になる。** 応答は `{ constraint }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_constraint` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `constraint_not_found` | 制約が無い、別の project の物 | 不可 | 一覧を読み直す |
| 409 | `constraint_revision_conflict` | 番号が違う | 不可 | 読み直して出し直す |

| 入力・状況 | 期待結果 |
|---|---|
| 正しい番号で `kind` を変える | `revision` が 1 上がる |
| 別の project の制約を指す | 404。何も変わらない |

## project.constraint.delete

| 項目 | 内容 |
|---|---|
| 目的 | 制約を消す |
| 口 | `DELETE …/constraints/{id}?expectedRevision=` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 行を消す。企画概要書の自動更新を予約する |
| 使う相手 | `browser` |

`expectedRevision` は必須で、1 以上の整数。応答は `{ "deleted": true }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `expected_revision_required` | 番号が無い、1 以上の整数でない | 不可 | 要求を直す |
| 404 | `constraint_not_found` | 制約が無い、別の project の物 | 不可 | 消えているなら終わり |
| 409 | `constraint_revision_conflict` | 番号が違う | 不可 | 読み直して出し直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ要求を二度送る | 二度目は 404 |
| 古い番号で消す | 409。制約は残る |

## project.visual.list

| 項目 | 内容 |
|---|---|
| 目的 | 企画の見た目の画像の一覧を、画像の中身を除いて読む |
| 口 | `GET …/visuals` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` (ビジュアル、企画概要書、シーンの編集) |

応答は `{ canEdit, max: 30, items }`。登録した順。登録の上限が 30 枚なので、ページの指定は無い。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 画像を登録した後 | `items` に出る。`dataUrl` は入らない |
| 削除した画像 | 企画概要書の版が使っていても、出ない |

## project.visual.read

| 項目 | 内容 |
|---|---|
| 目的 | 画像を一枚、中身ごと読む |
| 口 | `GET …/visuals/{id}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

応答は `{ visual }` で、ビジュアルに `dataUrl` を足した形。`dataUrl` は 5592470 字までなので、応答は 5.4 MiB ほどになる。
画像の中身は、登録の後に変わらない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `visual_not_found` | 画像が無い、消した、別の project の物 | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 登録した画像を読む | 登録で送った `dataUrl` と同じ |
| 別の project の画像 | 404 |

## project.visual.create

| 項目 | 内容 |
|---|---|
| 目的 | 画像を一枚登録する |
| 口 | `POST …/visuals` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 画像を足す。**企画概要書の自動更新は予約しない** (まだ使っている版が無いため) |
| 使う相手 | `browser` |
| 要求の大きさ | 5608854 バイト |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `kind` | 文字列 | 必須 | `key_visual`、`concept_art`、`screenshot` |
| `label` | 文字列 | 必須 | 1〜60 字、改行なし (前後の空白は除く) |
| `note` | 文字列 | 任意 | 1000 字まで (同上) |
| `featured` | 真偽 | 任意 | 既定は偽 |
| `dataUrl` | 文字列 | 必須 | `data:image/png`、`image/jpeg`、`image/webp` の base64。5592470 字まで。戻した画像は 1 バイト〜4 MiB で、先頭の印が種類と合うこと |

応答は 201 `{ visual }` (画像の中身は入らない)。同じ要求を二度送ると、二つできる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_visual` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `invalid_scene_image` | 画像の形が違う、種類と中身が合わない | 不可 | 画像を選び直す |
| 413 | `scene_image_too_large` | 本文が上限を超える、画像が 4 MiB を超える | 不可 | 画像を小さくする |
| 422 | `visual_limit_reached` | 30 枚ある。`detail` は `{ max }` | 不可 | 使わない画像を消す |

| 入力・状況 | 期待結果 |
|---|---|
| JPEG を `data:image/png` として送る | 400 `invalid_scene_image`。画像は増えない |
| 30 枚ある project に足す | 422。消した画像は数えない |

## project.visual.update

| 項目 | 内容 |
|---|---|
| 目的 | 画像の種類、名前、メモ、一押しの印を直す。中身は変えられない |
| 口 | `PUT …/visuals/{id}` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 画像の行を書き、`revision` を 1 上げる。企画概要書の自動更新を予約する |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `kind`、`label`、`note` | 文字列 | `kind` と `label` は必須 | [`project.visual.create`](#projectvisualcreate) と同じ。**`note` を省くと空になる** |
| `featured` | 真偽 | 必須 | |
| `expectedRevision` | 整数 | 必須 | 1〜2147483646 |

応答は `{ visual }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_visual` | 要求の形が違う (`dataUrl` を送ったときも) | 不可 | 要求を直す |
| 404 | `visual_not_found` | 画像が無い、消した、別の project の物 | 不可 | 一覧を読み直す |
| 409 | `visual_revision_conflict` | 番号が違う | 不可 | 読み直して出し直す |

| 入力・状況 | 期待結果 |
|---|---|
| 一押しの印だけを変える | `revision` が 1 上がる。画像は同じ |
| 古い番号で送る | 409。何も変わらない |

## project.visual.delete

| 項目 | 内容 |
|---|---|
| 目的 | 画像を一覧から消す |
| 口 | `DELETE …/visuals/{id}?expectedRevision=` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | 企画概要書の版が使っていれば、消した印を付けて画像を残す。使っていなければ、行を消す。企画概要書の自動更新を予約する |
| 使う相手 | `browser` |

`expectedRevision` は必須で、1 以上の整数。応答は `{ "deleted": true }`。画像を残したかどうかは、応答では分からない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `expected_revision_required` | 番号が無い、1 以上の整数でない | 不可 | 要求を直す |
| 404 | `visual_not_found` | 画像が無い、すでに消した、別の project の物 | 不可 | 消えているなら終わり |
| 409 | `visual_revision_conflict` | 番号が違う | 不可 | 読み直して出し直す |

### ビジュアルの状態

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| Ø | 登録。30 枚に満たない | 行を足す | 登録済み | 201 | 二度目は別の画像になる |
| 登録済み | 更新。番号が合う | 行を書く | 変更なし | `{ visual }` | 二度目は 409 |
| 登録済み | 削除。企画概要書の版が使う | 消した印を付ける | 消した印付き | `{ deleted }` | 二度目は 404 |
| 登録済み | 削除。どの版も使わない | 行を消す | Ø | `{ deleted }` | 二度目は 404 |
| 登録済み | 更新、削除。番号が違う | 無し | 変更なし | 409 | 読み直す |
| 消した印付き | 読み取り、更新、削除 | 無し | 変更なし | 404 | 戻す操作は無い |
| 消した印付き | 企画概要書を消し、どの版も使わなくなる | 行を消す | Ø | 企画概要書の削除の応答 | 不要 |

| 入力・状況 | 期待結果 |
|---|---|
| 企画概要書の版が使う画像を消す | 一覧から消える。前の版の紙面には残る |
| 同じ要求を二度送る | 二度目は 404 |
