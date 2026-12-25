---
title: 企画概要書・機能説明書の API
type: interface
service: praeforma
domain: concept-sheet
status: current
---

# 企画概要書・機能説明書の API

プロジェクトの材料から、AI が紙面や説明書の案を作り、人が読んで使うための API を定める。機能の要件は
[concept-sheet.md](../feature/concept-sheet.md)、[feature-manual.md](../feature/feature-manual.md)、保存の形は
[schema/concept-sheets.md](../schema/concept-sheets.md)、[feature-manual.md](../data/schema/feature-manual.md) にある。

各節に書いていない項目とエラーは [共通の決まり](api/README.md) に従う。口の `…` は `/api/projects/{pid}` を指す。
実装は `native/src/pf/areas/a03_concept_sheets/` と `native/src/pf/routes/manuals.cpp`。

**保存の仕方が二つで違う。** 企画概要書の生成は、終わると新しい版としてすぐに保存され、一覧に出る。機能説明書の生成は
案だけを保存し、[`manual.save`](#manualsave) で人が確かめるまで、読む人には見えない。

この領域で繰り返し使う形:

- 鮮度: 企画概要書は `current` か `outdated`。機能説明書は、元の仕様を読めないときの `unavailable` を加えた 3 つ
- 紙面 (`sheet`): `id, projectId, revision, updatedAt, rv, latestRv, kind, createdAt, autoUpdate, design, images[], visuals[], source, freshness`。
  `revision` は書き込みの版一致に、`rv` は版の番号に使い、別々に数える
- 説明書の文書 (`document`): 下の [`manual.save`](#manualsave) の表

## concept-sheet.list

| 項目 | 内容 |
|---|---|
| 目的 | 企画概要書の最新版を、更新の新しい順に一覧する |
| 口 | `GET …/concept-sheets` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` (プロジェクトのタブと、全プロジェクトの一覧) |

`limit`、`offset` は共通の決まりのとおりで、整数に限る。応答は `{ canEdit, hasMore, items }`。`items` の各行は
`{ id, title, catchcopy, concept, sceneLabel, updatedAt, rv, autoUpdate, freshness }` で、紙面の HTML と画像を含まない。

- 古い形 (紙面の HTML を持たない) の行は、頁に数えた後で落とす。`items` が `limit` より少なくても `hasMore` は真になりうる。
- `canEdit` は `owner`、`planner`、`designer` で真。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_page` | `limit` か `offset` が整数でない | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| シートが 101 枚あり `limit=100` | 100 件と `hasMore: true` |
| 版を作った後に UX を書き換える | その行の `freshness` が `outdated` |

## concept-sheet.read

| 項目 | 内容 |
|---|---|
| 目的 | 企画概要書の最新版を、画像と版の一覧を付けて読む |
| 口 | `GET …/concept-sheets/{id}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` (表示と、一覧の縮小表示) |

応答は `{ sheet, versions, canEdit }`。`versions` は `{ rv, kind, createdAt }` の全部を新しい順に並べる。

- `sheet.design.html` の画像は `{{IMAGE_n}}` の差し込み口で、`sheet.images[n]` の `dataUrl` を呼ぶ側が埋める。
- `images[n].dataUrl` が空の文字列なら、版を作った時のビジュアルが残っていない。
- 画像は 1 枚 4 MiB、6 枚、合計 16 MiB まであるので、応答は 20 MiB を超えることがある。サービス間 transport に載せるときは、
  画像を紙面から分ける。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `concept_sheet_not_found` | シートが無い、古い形の行 | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 使ったビジュアルを一覧から消した後に読む | 画像は残り、`freshness` は `outdated` |
| 別の project のシート | 404 |

## concept-sheet.version.read

| 項目 | 内容 |
|---|---|
| 目的 | 過去の版の紙面を読む |
| 口 | `GET …/concept-sheets/{id}/versions/{rv}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

`rv` は 1 以上の整数。応答の形と大きさは [`concept-sheet.read`](#concept-sheetread) と同じで、`sheet.rv` が指した版になる。
`sheet.revision` と `sheet.autoUpdate` は、版ではなくシートの今の値である。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_rv` | 1 以上の整数でない | 不可 | 要求を直す |
| 404 | `concept_sheet_not_found` | シートが無い | 不可 | 一覧を読み直す |
| 404 | `concept_sheet_version_not_found` | 版が無い | 不可 | `versions` から選び直す |

| 入力・状況 | 期待結果 |
|---|---|
| 版が 3 つあるシートの `rv=1` | `sheet.rv` が 1、`sheet.latestRv` が 3 |
| `rv=4` | 404 `concept_sheet_version_not_found` |

## concept-sheet.generate

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、UX・仕様・ビジュアルから企画概要書を一枚作るか作り直し、紙面の要点と保存の結果を受け取る |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner`、`planner`、`designer` の利用者の証明 |
| 副作用 | あり。シートの版を一つ足す。UX のキャッチコピーが空なら、AI の案で埋める |
| 使う相手 | `browser` |
| `waitMs` | 1000。終わるまで数分から十数分かかるので、`material` が終わったら待たずに `pending` で答えてよい |
| `timeoutMs` | 2430000。`after` でつながる単位の上限 (5 + 1505 + 905 + 5 秒) に、終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `true`。版を足す副作用がある。再起動で子プロセスは失われるので、途中の `design` は `failed` (`interrupted`) で終える |
| `cancel` | `cooperative`。`design` では Codex CLI の子プロセスを止める |
| 同時に進める数 | project ごとに 1。サービス全体で 2。**自動更新も同じ枠を使う。** 超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `id` | UUID | 必須 | シートの番号。作るときは呼ぶ側が新しく決める |
| `expectedRevision` | 整数 | 必須 | 0〜2147483646。作るときは 0、作り直すときは読んだ `revision` |
| `visualIds` | 文字列の配列か `keep` | 必須 | 1〜6 件 (1 件は 1〜64 字、重なり不可)。並びが候補の順。`keep` は前の版の候補を使う |
| `instructions` | 文字列 | 任意 | 2000 字まで (前後の空白は除く)。既定は空 |

知らない項目は拒否する。

### チェーンの形

```text
concept-sheet
├─ material                          材料と画面の候補をそろえる
├─ design        after material      紙面を作る (AI)
│  ├─ attempt    key=1               一度目
│  └─ attempt    key=2, after 一度目   直し。一度目が確認に通らなかったときだけ足す
└─ save          after design        新しい版として保存する
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `material` | - | 必須 | `uxGoalRevision:整数, specs:整数 (100 まで), candidates:{ visual:Id, label:文字列, kind:文字列 }[] (1〜6 件)` | `ux-empty`、`visuals-required`、`invalid-image`、`images-too-large` (どれも再試行不可) | 自分 | DB の読み取り。上限 5 秒 |
| `design` | `material` | 必須 | `title, catchcopy, concept, scene:{ index, label }, sections:文字列[] (10 件まで), model` | 最後の `attempt` の理由。材料が足りないと AI が断ったときは `insufficient-ux` (再試行不可)。残る副作用は `none` | 自分 (Codex CLI の子プロセス) | 子の合計 |
| `attempt`。`key` は `1` か `2` | 二度目だけ、一度目 | 任意 | `issues:文字列[]` (確認に通らなかった点) | `astra-unavailable`、`astra-failed`、`astra-no-output`、`check-failed` (どれも再試行可) | 自分 (Codex CLI の子プロセス) | 計っていない。上限は一度目 25 分、二度目 15 分。後始末 5 秒ずつ |
| `save` | `design` | 必須 | `revision:整数, rv:整数, catchcopyFilled:真偽` | `source-changed`、`visual-removed`、`revision-conflict` (再試行不可)。残る副作用は `none` | 自分 | DB の書き込み。上限 5 秒 |

- 深さは 3。単位の数は最大 6。渡された `call` の深さが 6 を超えるか、`unitLimit` が 6 より小さければ `CHAIN_LIMIT_EXCEEDED`。
- 並列に進む単位は無い。二度目の `attempt` は、一度目が `check-failed` のときだけ足す。起動できない、時間切れ、途中で止まった
  ときは足さずに `design` を終える。時間切れなら `design` も `failed` (`llm-timed-out`) とする。
- `design` の結果は確定前の案である。`save` が失敗すると、紙面はどこにも残らない。紙面の HTML は大きいので結果に入れず、
  保存した後に [`concept-sheet.read`](#concept-sheetread) で読む。
- `save` は、キャッチコピーの穴埋め、版の追加、記録を一つのトランザクションで書く (今は穴埋めだけ先に確定する)。
- 生成を始めた後に、UX (プロジェクト名、キャッチコピー、制約、コアドメインの価値を含む) が変わっていれば `source-changed` で
  保存しない。仕様とビジュアルの名前やメモが変わっただけなら保存し、`freshness` が `outdated` になる。
- AI を待つ間は、DB の接続を持たない。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。

| 項目 | 型 | 内容 |
|---|---|---|
| `sheet` | UUID | 要求の `id` |
| `revision` / `rv` | 整数 | 保存した後の番号 |
| `catchcopyFilled` | 真偽 | UX のキャッチコピーを AI の案で埋めたか |

要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) と、チェーンの仕様の code を使う。`expectedRevision` が今の番号と
違えば `PF_CONFLICT`、`visualIds` の中に無い物があれば `PF_NOT_FOUND`、シートが無いのに `keep` なら `PF_INVALID_ARGUMENT`。
根の失敗は `child-failed`。

### 状態と受け入れケース

今の生成の状態と自動更新の予約は [`concept-sheet.generation.read`](#concept-sheetgenerationread) に書く。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| AI の代役がすぐ答え、全体が 1 秒以内に終わる | `succeeded` の応答一つ。push は無い |
| AI に 6 分かかる | 1 秒で `pending`。`material` の結果が入っている。`design`、`save` の順に push で届き、根が `succeeded` |
| 一度目の紙面にキャッチコピーが載っていない | `attempt` の 1 が `check-failed`、2 が `succeeded`、`design` も `succeeded`。版は一つだけ増える |
| 二度とも確認に通らない | `design` は `check-failed` で `failed`、`save` は `skipped`、根は `failed`。版は増えない |
| 生成の途中で UX のターゲットを書き換える | `save` は `source-changed` で `failed`。版もキャッチコピーも変わらない |
| 自動更新が同じ project で動いている | `CHAIN_BUSY`。自動更新は続く |
| 途中で取り消す | 子プロセスが止まり、根は `cancelled`、`effect` は `none` |
| 途中で Praeforma が再起動する | `ReadChain` は、`design` が `interrupted` の `failed` の封筒を返す |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/concept-sheets/generate`。本文は 64 KiB まで。確認を済ませて 202 `{ id, state: "running" }` を返し、裏で進める。画面は `GET …/concept-sheets/generation` を 10 秒ごとに読む |
| 今のエラー | すぐ返るもの: 400 `invalid_concept_sheet_request` (本文の上限も同じ)、`scene_images_required`、`invalid_visual_selection`、`invalid_scene_image`、404 `concept_sheet_not_found`、409 `concept_sheet_revision_conflict`、413 `scene_image_too_large`、`scene_images_too_large`、422 `concept_sheet_ux_empty`、`concept_sheet_visuals_required`、`visual_limit_reached` (古い形の画像をビジュアルへ移すとき)、429 `concept_sheet_generation_busy`。後から状態に残るもの: [`concept-sheet.generation.read`](#concept-sheetgenerationread) の表 |
| 今の相手 | 画面 (`web/src/components/concept-sheets/ConceptSheetGenerator.tsx`、`ConceptSheetWorkspace.tsx`) |
| 変わること | 問い合わせを繰り返さなくてよい。どこまで進んだか、何が確認に通らなかったかが見える。取り消せる。**再起動で消えた生成が、成功と区別できる** (今はどちらも状態が `null` になる) |
| 並べて動かす間 | 画面を替えるまで今の口を残す。自動更新は要求から始まらないのでチェーンにせず、`GET …/generation` は自動更新のために残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## concept-sheet.generation.read

| 項目 | 内容 |
|---|---|
| 目的 | 生成が動いているか、失敗したか、自動更新がいつ走るかを読む |
| 口 | `GET …/concept-sheets/generation` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` (生成か予約がある間、10 秒ごと) |

応答は `{ job, autoUpdate: { scheduledAt } }`。`scheduledAt` は予約の時刻か `null`。固有のエラーは無い。

| `job` | 形 |
|---|---|
| 動いている | `{ sheetId, trigger, state: "running", startedAt }` |
| 失敗した | `{ sheetId, trigger, state: "failed", startedAt, finishedAt, error }` |
| それ以外 | `null`。まだ作っていない、成功した、再起動した、の区別は無い |

`trigger` は `manual` (人の作成と作り直し) か `auto` (自動更新)。`error` は次のどれか。

| `error` | 条件 | 復旧 |
|---|---|---|
| `astra_unavailable` | Codex CLI を起動できない | 導入を確かめて作り直す |
| `astra_failed`、`astra_no_output` | 途中で止まった、結果が空 | ログインを確かめて作り直す |
| `astra_timeout` | 一度目が 25 分、直しが 15 分を超えた | 候補を減らすか、作り直す |
| `concept_sheet_insufficient_ux` | 材料が足りないと AI が断った | UX を書き足す |
| `concept_sheet_quality_check_failed` | 二度とも確認に通らない。通らなかった点は残らない | 作り直す |
| `concept_sheet_source_changed` | 生成の間に UX が変わった | 作り直す |
| `concept_sheet_visual_removed`、`concept_sheet_revision_conflict` | 使うビジュアルが消えた、シートが変わった、消えた | 読み直して作り直す |
| `concept_sheet_generation_failed` | 想定していない失敗 | 作り直す |

自動更新では、始める前の確認の失敗 (`concept_sheet_ux_empty`、`concept_sheet_visuals_required` など) もここに残る。

### 生成と予約の状態

どちらも今はプロセスのメモリだけにある。状態は project ごとに一つで、新しい生成が前の失敗を上書きする。

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| 無し、失敗 | 作成、作り直し。全体で 2 本に満たない | 枠を取り、裏で生成を始める | 動いている | 202 | 動いている間の同じ要求は 429、成功した後は 409 |
| 動いている | 同じ project の作成、作り直し | 無し | 変更なし | 429 `concept_sheet_generation_busy` | 終わるのを待つ |
| 動いている | 生成が成功 | 版を足す | 無し | `job` は `null` | 一覧を読み直す |
| 動いている | 生成が失敗 | 版は足さない | 失敗 | `job.error` | 上の表 |
| 動いている、失敗 | サービスの停止、再起動 | 停止では子プロセスを止める。版は足さない | 無し | `job` は `null` | 人の生成は、もう一度作る |
| 予約なし、予約あり | 仕様、制約、目指す価値の書き込み、ビジュアルの更新と削除、自動更新を ON にする | 10 分後に予約する。予約があれば数え直す | 予約あり | `scheduledAt` | - |
| 予約あり | 時刻が来て、枠が空いている | 自動更新が ON の古いシートを、古く作った順に一枚ずつ作り直す | 予約なし | `job.trigger` が `auto` | 失敗したシートは、次の変更まで飛ばす |
| 予約あり | 時刻が来て、枠が埋まっている | 無し | 予約あり (また 10 分後) | `scheduledAt` | 自動 |
| 予約あり | サービスの停止、再起動 | 起動の時に、古いシートのある project を予約し直す | 予約あり | `scheduledAt` | 自動 |

| 入力・状況 | 期待結果 |
|---|---|
| 生成が動いている間に読む | `job.state` が `running` |
| 仕様を足した直後に読む | `scheduledAt` がおよそ 10 分後 |

## concept-sheet.auto-update.set

| 項目 | 内容 |
|---|---|
| 目的 | シートごとに、自動更新をするかどうかを決める |
| 口 | `PUT …/concept-sheets/{id}/auto-update` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | シートの設定を書く。`revision` と `updatedAt` は変えない。ON にすると自動更新を予約する |
| 使う相手 | `browser` |

要求は `enabled` (真偽) だけで、必須。応答は `{ autoUpdate }`。作った直後のシートは ON になっている。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_auto_update` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `concept_sheet_not_found` | シートが無い | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 古いシートを ON にする | 200。`scheduledAt` がおよそ 10 分後になる |
| OFF にした後に仕様を変える | 予約は入るが、そのシートは作り直されない |

## concept-sheet.delete

| 項目 | 内容 |
|---|---|
| 目的 | 企画概要書を、すべての版と一緒に消す |
| 口 | `DELETE …/concept-sheets/{id}?expectedRevision=` |
| 認可 | `owner`、`planner`、`designer` |
| 副作用 | シートと版を消す。どの版も使わなくなった、削除済みのビジュアルも片付ける。元に戻せない |
| 使う相手 | `browser` |

`expectedRevision` は 1 以上の整数で、必須。応答は `{ "deleted": true }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `expected_revision_required` | 番号が無い、1 以上の整数でない | 不可 | 要求を直す |
| 404 | `concept_sheet_not_found` | シートが無い | 不可 | 不要 |
| 409 | `concept_sheet_revision_conflict` | 番号が違う | 不可 | 読み直して出し直す |

| 入力・状況 | 期待結果 |
|---|---|
| 作り直しが動いているシートを消す | 200。動いていた生成は `concept_sheet_revision_conflict` で失敗し、シートは戻らない |
| 古い番号を送る | 409。何も消えない |

## manual.list

| 項目 | 内容 |
|---|---|
| 目的 | 機能説明書を、更新の新しい順に一覧する |
| 口 | `GET …/manuals` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

`limit`、`offset` は共通の決まりのとおりで、整数に限る。応答は `{ canEdit, hasMore, items: { id, title, published }[] }`。
`title` は保存済みの文書のもので、まだ無ければ案のもの。`canEdit` は `viewer` 以外で真。

`viewer` には、保存済みの文書が無い行を返さない。頁に数えた後で落とすので、`items` が空でも `hasMore` は真になりうる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_page` | `limit` か `offset` が整数でない | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| 案だけの説明書を `planner` が読む | `published: false` で出る |
| 同じ物を `viewer` が読む | 出ない |

## manual.source.list

| 項目 | 内容 |
|---|---|
| 目的 | 説明書の元にできる仕様か断片を選ぶ |
| 口 | `GET …/manuals/sources` |
| 認可 | `viewer` 以外 |
| 副作用 | なし |
| 使う相手 | `browser` |

`kind=fragment` なら断片、それ以外なら仕様を、番号の順に返す。`limit`、`offset` は共通の決まりのとおりで、整数に限る。
応答は `{ items: { id, title }[], hasMore }`。断片の `id` は `fragment:` で始まり、`title` は本文の先頭 80 字に「（断片）」を足した物。
この `id` を、そのまま [`manual.generate`](#manualgenerate) の `specId` に使う。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_page` | `limit` か `offset` が整数でない | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| 消した仕様がある project | 消した仕様は出ない |

## manual.read

| 項目 | 内容 |
|---|---|
| 目的 | 機能説明書を一つ読む |
| 口 | `GET …/manuals/{id}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

応答は `{ manual, canEdit }`。`manual` は `{ id, projectId, revision, updatedAt, freshness, document }`。`viewer` 以外には、案の
`proposal`、案の元の `source`、保存済みの文書の元の `publishedSource` を足す。`source` は、渡した実装の資料の全文を含む。

`freshness` は、保存済みの文書 (無ければ案) を作ってから、仕様か執筆の規則 (`skills/feature-manual/SKILL.md`) が変わると
`outdated` になる。実装の変化は、資料を渡し直した時にだけ分かる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `manual_not_found` | 説明書が無い、`viewer` が案だけの物を読んだ | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 保存した後に、元の仕様の本文を変える | `freshness` が `outdated`。文書はそのまま読める |
| 元の仕様を消す | `freshness` が `unavailable` |

## manual.generate

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、仕様と渡した実装の資料から機能説明書の案を作り、通らなかった点か、保存した番号を受け取る |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `viewer` 以外の利用者の証明 |
| 副作用 | あり。案と、案の元を保存する。保存済みの文書は変えない |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 270000。`after` でつながる単位の上限 (5 + 125 + 125 + 5 秒) に、終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `true`。案を保存する副作用がある。再起動で LLM の子プロセスは失われるので、途中の `draft` は `failed` (`interrupted`) で終える |
| `cancel` | `cooperative`。`draft` では LLM の子プロセスを止める |
| 同時に進める数 | project ごとに 1。サービス全体で 2。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `id` | UUID | 必須 | 説明書の番号。作るときは呼ぶ側が新しく決める |
| `expectedRevision` | 整数 | 必須 | 0 以上。作るときは 0、作り直すときは読んだ `revision` |
| `specId` | 文字列 | 必須 | 1〜100 字。仕様の Id か、`fragment:` と断片の Id |
| `implementation.reference` | 文字列 | 必須 | 1〜300 字。資料の出どころ |
| `implementation.version` | 文字列 | 必須 | 1〜200 字 |
| `implementation.content` | 文字列 | 必須 | 20〜80000 字 |

`implementation` の文字数は、前後の空白を除いて数える。知らない項目は拒否する。

### チェーンの形

```text
manual-draft
├─ material                        仕様と執筆の規則を読む
├─ draft        after material     案を書く (LLM)
│  ├─ attempt   key=1              一度目
│  └─ attempt   key=2, after 一度目  直し。一度目が確認に通らなかったときだけ足す
└─ save         after draft        案を保存する
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `material` | - | 必須 | `spec:文字列, chars:整数` (LLM に渡す資料の長さ) | `material-too-large` (再試行不可。180,000 字を超える) | 自分 | DB の読み取り。上限 5 秒 |
| `draft` | `material` | 必須 | `title:文字列, sections:整数, steps:整数` | 最後の `attempt` の理由。残る副作用は `none` | 自分 | 子の合計 |
| `attempt`。`key` は `1` か `2` | 二度目だけ、一度目 | 任意 | `issues:文字列[], reason:文字列` (1000 字まで)。失敗したときも入れる | [LLM の共通の理由](api/README.md#チェーンの-api)、`check-failed` (再試行可。形か言葉が決まりに合わない)、`insufficient-material` (再試行不可。資料が足りないと AI が断った) | 自分 (`claude` の子プロセス) | 計っていない。上限 120 秒 + 後始末 5 秒 |
| `save` | `draft` | 必須 | `revision:整数` | `source-changed`、`revision-conflict` (再試行不可)。残る副作用は `none` | 自分 | DB の書き込み。上限 5 秒 |

- 深さは 3。単位の数は最大 6。渡された `call` の深さが 6 を超えるか、`unitLimit` が 6 より小さければ `CHAIN_LIMIT_EXCEEDED`。
- 並列に進む単位は無い。二度目の `attempt` は、一度目が `check-failed` のときだけ足す。JSON として読めない出力も
  `check-failed` とし、`llm-bad-output` は使わない。
- `draft` の結果は、保存する前の案の大きさだけである。本文は [`manual.read`](#manualread) の `proposal` で読む。
- 生成の間に元の仕様が変わったら、`source-changed` で保存しない。
- LLM を待つ間は、DB の接続を持たない (今も持たない)。

### 応答とエラー

`data` は `succeeded` のときだけ入れ、`{ manual:UUID, revision:整数 }` とする。要求の拒否は
[チェーンの共通の code](api/README.md#チェーンの-api) と、チェーンの仕様の code を使う。`expectedRevision` が今の番号と違えば
`PF_CONFLICT`、仕様か断片が無ければ `PF_NOT_FOUND`。根の失敗は `child-failed`。

### 状態と受け入れケース

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| 無し | 生成。`expectedRevision` が 0 | 案を保存する | 案だけ | `revision` は 1 | 同じ要求は番号の違いで拒否 |
| 案だけ、保存済み | 生成。番号が同じ | 案を差し替える。保存済みの文書は残す | 変更なし | `revision` が 1 上がる | 読み直して出し直す |
| 案だけ、保存済み | [`manual.save`](#manualsave)。元の仕様と規則が変わっていない | 文書を書く。案は残す | 保存済み | `revision` が 1 上がる | 読み直して出し直す |
| 案だけ、保存済み | 生成か保存。番号か元の仕様が違う | 無し | 変更なし | 番号の違い、`source-changed` | 読み直すか、作り直す |

消す操作は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| LLM の代役がすぐ答え、全体が 1 秒以内に終わる | `succeeded` の応答一つ。push は無い |
| LLM に 40 秒かかる | 1 秒で `pending`。`material` の結果が入っている。`draft`、`save` の順に push で届き、根が `succeeded` |
| 一度目の案に「データベース」が入っている | `attempt` の 1 は `check-failed` で、`issues` に置き換える言葉が入る。2 が通れば根は `succeeded` |
| 資料が足りず、AI が断る | `attempt` は `insufficient-material`、`reason` に理由。`save` は `skipped`、根は `failed`。案は変わらない |
| LLM が 120 秒で終わらない | `attempt` と `draft` は `failed` (`llm-timed-out`)、`save` は `skipped`、根は `failed` |
| ほかの project で 2 本が動いている | `CHAIN_BUSY` |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/manuals/generate`。本文は 400000 バイトまで。終わるまで答えず (最長で LLM 二回分の 240 秒)、201 `{ id, revision }` を返す |
| 今のエラー | 400 `invalid_manual_source`、404 `manual_spec_not_found`、409 `manual_revision_conflict`、`manual_source_changed`、413 `manual_source_too_large`、422 `manual_insufficient_material` (`detail.reason`)、`manual_quality_check_failed` (`detail.issues`)、429 `manual_generation_busy`、`llm_busy`、502 `manual_generation_failed`、`manual_generation_too_large`、503 `manual_writer_unavailable`、504 `manual_generation_timeout` |
| 今の相手 | 画面 (`web/src/components/manuals/ManualWorkspace.tsx`、`ManualEditor.tsx`) |
| 変わること | 1 秒で受付が分かる。通らなかった点が、直しの前から見える。取り消せる |
| 並べて動かす間 | 画面を替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## manual.save

| 項目 | 内容 |
|---|---|
| 目的 | 人が確かめた文書を、読む人に見える説明書として保存する |
| 口 | `PUT …/manuals/{id}` |
| 認可 | `viewer` 以外 |
| 副作用 | 文書と、その元を書く。案は残す |
| 使う相手 | `browser` |
| 要求の大きさ | 200000 バイト。超えると 413 `payload_too_large` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `expectedRevision` | 整数 | 必須 | 1 以上 |
| `basis` | 文字列 | 必須 | `proposal` (案を元に保存する)、`saved` (保存済みの文書を直す) |
| `document.title` | 文字列 | 必須 | 1〜100 字 |
| `document.purpose` | 文字列 | 必須 | 1〜1200 字 |
| `document.sections` | `{ heading (1〜100), text (1〜1200) }[]` | 必須 | 1〜12 件 |
| `document.diagram.caption` | 文字列 | 必須 | 1〜300 字 |
| `document.diagram.steps` | `{ label (1〜200), branches: { condition (1〜150), result (1〜250) }[] (4 件まで) }[]` | 必須 | 2〜12 件 |

文字数は前後の空白を除いて数える。知らない項目は拒否する。文書のどこかに `API`、`schema`、`データベース` などの決まった技術の言葉、
`<` と英字で始まるタグ、コードの囲みがあれば拒否する。応答は `{ id, revision }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_manual_document` | 要求の形が違う、使えない言葉がある | 不可 | `detail` を見て直す |
| 404 | `manual_not_found` | 説明書が無い | 不可 | 一覧を読み直す |
| 409 | `manual_basis_missing` | `basis` が指す元が無い (まだ保存していないのに `saved` など) | 不可 | `proposal` で保存する |
| 409 | `manual_source_changed` | 元の仕様か執筆の規則が変わった、仕様が消えた | 不可 | 案を作り直す |
| 409 | `manual_revision_conflict` | 番号が違う | 不可 | 読み直して出し直す |

| 入力・状況 | 期待結果 |
|---|---|
| 作った直後の案を `basis: "proposal"` で保存する | 200。`viewer` の一覧に出る |
| 本文に「データベース」を入れる | 400。`detail` に置き換える言葉が入る |
