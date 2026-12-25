---
title: 仕様・ドメイン・オブジェクトの API
type: interface
service: praeforma
domain: spec-authoring
status: current
---

# 仕様・ドメイン・オブジェクトの API

仕様、ドメイン、オブジェクト (アクター) の読み書きと、ドメインの定義、ビジネスドメインの提案、Anatomia との突き合わせの
API を定める。要件は [domain-definition-links.md](../feature/domain-definition-links.md)、
[domain-relations.md](../feature/domain-relations.md)、[business-domain-proposals.md](../feature/business-domain-proposals.md)、
[anatomia-scene-proposals.md](../feature/anatomia-scene-proposals.md) に、保存の形は
[spec.md](../data/schema/spec.md)、[domain.md](../data/schema/domain.md)、[object.md](../data/schema/object.md) にある。

各節に書いていない項目とエラーは [共通の決まり](api/README.md) に従う。口の `…` は `/api/projects/{pid}` を指す。
実装は `native/src/pf/routes/` の `read_core.cpp`、`write_core.cpp`、`domain_definitions.cpp` と、`native/src/pf/areas/` の
`a06_conversations/domain_proposals.cpp`、`a07_anatomia/`。

この領域に共通の決まり:

- **要求の項目名と、応答の項目名は形が違う。** 仕様、ドメイン、オブジェクトの書き込みは `domain_id` の形で送り、応答の行は
  `domainId` の形で返る。
- 「知らない項目は拒否する」と書いていない API は、知らない項目を捨てて進める。
- 消した project を 404 `project_not_found` にするのは `domain.proposal.*` と `domain.membership.*` だけである。ほかの API は、
  メンバーなら消した project も読み書きできる。
- 「要求の大きさ」が無い API の上限は、サービス全体の 16 MiB だけである。
- `limit` と `offset` の小数は、400 `invalid_limit` か `invalid_offset` になる。

この領域で繰り返し使う形:

- 仕様: `id, projectId, code, title, description (文字列か null), priority, category, preconditions (文字列[]), postconditions (文字列[]), measurements (計測[]), contracts (契約[]), status, version (整数), createdBy, createdAt, updatedAt, deletedAt (いつも null)`
- 仕様の対象: `id (整数), specId, kind, refId`
- 受け入れ条件: `id, specId, ordinal (整数), text, level, expression (文字列か null), kind, enabled (真偽), createdAt, updatedAt`
- ドメイン: `id, projectId, name, description, definitionKind ("core"、"business"、null), definitionValue (文字列), definitionSceneIds (文字列[]), definitionRevision (整数), color, icon, parentId, maxCount, requiredAttrs[], anatomiaDomain, createdAt, updatedAt`
- オブジェクト: `id, projectId, domainId, label, description, placeholderShape, placeholderColor, placeholderImageAssetId, parentObjectId, createdAt, updatedAt, deletedAt`
- 属性: `id (整数), objectId, key, value (何でも), inheritedFrom (いつも null), updatedAt`

Anatomia を呼ぶチェーンに共通の単位は `code-domains` (ドメインの一覧) と `code-scenes` (シーンの一覧) で、次のとおりとする。

- 失敗の理由は [Anatomia の共通の理由](api/README.md#チェーンの-api)。ドメインの一覧を結果に入れる API では、
  `code-domains` に `catalog-too-large` (再試行不可。500 件を超える) を足す。どちらも副作用は残らない。
- 失敗を空の一覧に置き換えない。Anatomia に無いことと、読めなかったことを、呼び出し元が見分けられるようにする。
- 上限は 300 秒。どちらの相手も、内容が変わっていれば解析から始める。
- 呼ぶ相手の操作は、`code-domains` が `An` の `domain.view.read`、`code-scenes` が `An` の `scene.graph.read` (`detail` は `false`)。`domain.view.read` は
  仮の名前で、Anatomia の定義で決める。
- Anatomia に渡す `unitLimit` は、呼び出しの単位を含めて 8 とする。
- 待つ間は、DB の接続を持たない。同時に進めるチェーンは、API ごとの上限のほか、この領域の合計で 16 までとし、超えたら
  `CHAIN_BUSY` とする (今の口は、Anatomia への要求を全部で 16 までとし、超えると 429 `anatomia_busy`)。

## spec.list

| 項目 | 内容 |
|---|---|
| 目的 | 仕様を、更新の新しい順に読む |
| 口 | `GET …/specs` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser`、`Ac` (仕様の取り込み)、Unity の拡張 |

`limit`、`offset` は共通の決まりのとおり。`status` を付けると、同じ値の仕様だけを返す (決めた値でなくてもエラーにせず、空を返す)。
応答は `{ items, total, limit, offset }` で、`items` は仕様の行、`total` は絞り込みに当たる全体の件数。並びは更新の新しい順で、同じ時刻なら `id` の降順。

- Actio は `limit=50` で、50 件に満たない頁が出るまで読む。各行の `id`、`projectId`、`code`、`title`、`status`、`priority` (文字列)、
  `description` (文字列か null)、`version` (数)、`preconditions` と `postconditions` (文字列の配列。項目が無いのは可) を検査し、
  **一つでも合わなければ一覧の全体を失敗にする。** これらの型と名前を変えない。
- 読む間に更新された仕様は頁を移るので、続けて読むと抜けや重なりが起こりうる。
- 画面は `limit=200` で、`total` まで読む。

固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 仕様が 60 件あり、`limit=50&offset=50` | `items` が 10 件 |
| `status=approved` | 承認済みの仕様だけ。消した仕様は出ない |

## spec.read

| 項目 | 内容 |
|---|---|
| 目的 | 仕様一つを、対象、受け入れ条件、未定義の箇所と合わせて読む |
| 口 | `GET …/specs/{sid}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `Ac` (取り込みの前の確認)。画面からの呼び出しは見つからなかった |

応答は次の四つを必ず持つ。

| 項目 | 型 | 内容 |
|---|---|---|
| `spec` | 仕様の行 | Actio は [`spec.list`](#speclist) と同じ項目を検査し、`id` と `projectId` が頼んだものと同じことも確かめる |
| `targets` | 仕様の対象の配列 | 並びは決まらない |
| `acceptance` | 受け入れ条件の配列 | `ordinal` の小さい順。Actio は `text` (文字列)、`enabled` (真偽)、`kind` (文字列。無いのは可) を検査する |
| `term_issues` | `{ kind, ids:文字列[], message }[]` | 計測と契約の、未定義の箇所と食い違い。無ければ `[]`。Actio は読み捨てる |

`term_issues` の `kind` は `measurement_target_undefined`、`measurement_observed_unit_mismatch`、`measurement_metric_conflict`、
`contract_condition_undefined`、`contract_judgement_undefined`、`contract_reward_undefined`、`contract_reward_unit_missing`、
`contract_grant_timing_undefined`。意味は [spec.md](../data/schema/spec.md) の「計測と契約」にある。

Actio は、検査を通した `spec` の項目と、`targets`、`acceptance` の全項目から指紋を作り、登録の時に読み直して比べる。
`targets` と `acceptance` は行の `id` や時刻も指紋に入るので、同じ内容で差し替えても「変更あり」になる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | 仕様が無い、消した、別の project | 不可 | 一覧を読み直す |
| 500 | `internal_error` | 保存済みの計測か契約が、決めた形でない | 不可 | 保存した値を直す |

| 入力・状況 | 期待結果 |
|---|---|
| 目標が空の計測を一つ持つ仕様 | `term_issues` に `measurement_target_undefined` が 1 件 |
| 別の project の仕様の番号 | 404 |

## spec.create

| 項目 | 内容 |
|---|---|
| 目的 | 仕様を一つ、対象と受け入れ条件を付けて登録する |
| 口 | `POST …/specs` |
| 認可 | `owner`、`planner` |
| 副作用 | 仕様、対象、受け入れ条件を一つのトランザクションで書く。版のパッチを上げ、履歴に `spec-added` を足す。変更の知らせを送る |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `code` | 文字列 | 必須 | 1〜100 字。project の中で一意。消した仕様の `code` も使えない |
| `title` | 文字列 | 必須 | 1〜200 字 |
| `description` | 文字列か null | 任意 | 20000 字まで |
| `priority` | 文字列 | 任意 | `must`、`should` (既定)、`could`、`wont` |
| `category` | 文字列 | 任意 | `behavior` (既定)、`appearance`、`data`、`interaction` |
| `status` | 文字列 | 任意 | `draft` (既定)、`review`、`approved`、`obsolete` |
| `preconditions`、`postconditions` | 文字列の配列 | 任意 | 件数と長さの上限は無い |
| `measurements` | 計測の配列 | 任意 | 50 件まで。`id` は配列の中で一意 |
| `contracts` | 契約の配列 | 任意 | 50 件まで。`id` は配列の中で一意 |
| `targets` | `{ kind, ref_id }[]` | 必須 | `kind` は `object`、`domain`、`project`、`layout`、`transition`。`ref_id` は 1 字以上。`domain` を一つ以上含む。件数の上限は無い |
| `acceptance` | 受け入れ条件の配列 | 任意 | 件数の上限は無い |

計測、契約、その中の `observed` と `reward` は、下の項目がすべて必須で、知らない項目を拒否する。文字列は前後の空白を除いてから長さを見る。

| 形 | 項目と値域 |
|---|---|
| 計測 | `id` (1〜64)、`subject` (200 まで)、`metric` (1〜200)、`unit` (1〜50)、`method` (2000 まで)、`period` (200 まで)、`target` (2000 まで)、`observed` (null か `{ value:有限の数, unit (1〜50), observedAt (40 までか null), ref (1〜500) }`) |
| 契約 | `id` (1〜64)、`subject` (200 まで)、`condition` (2000 まで)、`judgement` (2000 まで)、`reward { content (500 まで), amount (有限の数か null), unit (50 までか null) }`、`grantTiming` (500 まで)、`exceptions` (2000 まで) |
| 受け入れ条件 | `text` (必須。1〜2000)、`ordinal` (0 以上の整数。既定は並びの位置)、`level` (`manual` (既定)、`assertion`、`event`)、`expression` (文字列か null。`manual` 以外では必須)、`kind` (`positive` (既定)、`negative`)、`enabled` (既定 true)。`id` は送っても使わない |

応答は 201 `{ spec }`。対象と受け入れ条件は応答に入らない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `target_duplicated` | `targets` に同じ `kind` と `ref_id` が二度ある | 不可 | 重なりを除く |
| 400 | `expression_required_for_non_manual` | `manual` 以外の条件に `expression` が無いか空 | 不可 | 式を足す |
| 400 | `domain_required` | `targets` に `domain` が一つも無い | 不可 | ドメインを足す |
| 400 | `domain_not_available` | ドメインが無い、別の project のもの | 不可 | ドメインを読み直す |
| 409 | `spec_code_exists` | 同じ `code` の仕様がある (消したものを含む) | 不可 | `code` を変える |
| 409 | `already_exists` | 同じ `code` を同時に登録した。何も残らない | 不可 | 一覧を読み直し、`code` を変える |

`ref_id` には、同じ project の対象の番号を入れる。

| 入力・状況 | 期待結果 |
|---|---|
| `code`、`title`、ドメイン一つだけを送る | 201。`status` は `draft`、`version` は 1 |
| 同じ要求を二度送る | 二度目は 409 `spec_code_exists`。仕様は一つ |

## spec.update

| 項目 | 内容 |
|---|---|
| 目的 | 仕様の項目を、読んだ時の版を添えて書き換える |
| 口 | `PATCH …/specs/{sid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 送った項目だけを書き、`version` を 1 上げる。体系の版と履歴は変えない。変更の知らせを送る |
| 使う相手 | `browser` (計測と契約だけを送る) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `prev_version` | 整数 | 必須 | 1 以上。読んだ時の `version` |
| `title`、`description`、`priority`、`category`、`status`、`preconditions`、`postconditions`、`measurements`、`contracts` | [`spec.create`](#speccreate) と同じ | 任意 | 同じ。省いた項目は変えない。`description` は null で消せる |

`code`、対象、受け入れ条件はここでは変えられない。`prev_version` だけを送っても `version` は上がる。応答は `{ spec }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `not_found` | 仕様が無い、消した、別の project | 不可 | 一覧を読み直す |
| 409 | `version_conflict` | `prev_version` が今の版と違う。`detail` は `{ server_version, provided_version }` | 不可 | 読み直して出し直す |

同じ版の更新が同時に届いても、200 になるのは一つだけ。ほかは 409 になる。

### 仕様の状態

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| 無し | `spec.create` | 仕様、対象、受け入れ条件、履歴を書く | 送った `status` (既定 `draft`) | 201 | 二度目は 409 `spec_code_exists` |
| `draft`、`review`、`approved`、`obsolete` | `spec.update`。版が同じ | 項目を書き、版を 1 上げる | 送った `status`。順番の決まりは無く、どれへも移れる | 200 | 読み直して出し直す |
| 同上 | `spec.update`。版が違う | 無し | 変更なし | 409 `version_conflict` | 読み直す |
| 同上 | `spec.delete` | 消した時刻を書く | 消した | 200 | 二度目も 200 |
| 消した | 読み取り、`spec.update`、差し替え | 無し | 変更なし | 404 `not_found` | 戻す操作は無い |

| 入力・状況 | 期待結果 |
|---|---|
| 版 2 の仕様へ `prev_version: 2` と計測を送る | `version` が 3 になり、契約は変わらない |
| 版 2 の仕様へ `prev_version: 1` を送る | 409。仕様は変わらない |

## spec.delete

| 項目 | 内容 |
|---|---|
| 目的 | 仕様を一覧と詳細から外す |
| 口 | `DELETE …/specs/{sid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 消した時刻を書く。行、対象、受け入れ条件は残る。変更の知らせを送る |
| 使う相手 | 画面とほかのサービスからの呼び出しは見つからなかった |

応答は `{ "ok": true }`。仕様が無くても、別の project のものでも、すでに消してあっても同じ応答になる。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 消した後に読む | 404 `not_found` |
| 別の project の仕様の番号 | 200。その仕様は変わらない |

## spec.target.replace

| 項目 | 内容 |
|---|---|
| 目的 | 仕様の対象を差し替える |
| 口 | `PUT …/specs/{sid}/targets` |
| 認可 | `owner`、`planner` |
| 副作用 | 今の対象をすべて消してから、送った対象を足す。一つのトランザクションで書く。仕様の `version` は変えない。変更の知らせを送る |
| 使う相手 | 画面とほかのサービスからの呼び出しは見つからなかった |

要求は `targets` (必須。形は [`spec.create`](#speccreate) と同じ)。`[]` なら、すべて外す。登録の時と違い、`domain` が無くてもよい。
応答は `{ targets }` で、差し替えた後の行を返す。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `domain_not_available` | ドメインが無い、別の project のもの | 不可 | ドメインを読み直す |
| 404 | `not_found` | 仕様が無い、消した、別の project | 不可 | 一覧を読み直す |
| 400 | `target_duplicated` | 同じ `kind` と `ref_id` が二度ある。元の対象は残る | 不可 | 重なりを除く |

| 入力・状況 | 期待結果 |
|---|---|
| ドメイン一つとシーン一つを送る | 対象がその 2 件だけになる |
| 別の project のドメインを含む | 400。対象は変わらない |

## spec.acceptance.replace

| 項目 | 内容 |
|---|---|
| 目的 | 仕様の受け入れ条件を差し替える |
| 口 | `PUT …/specs/{sid}/acceptance` |
| 認可 | `owner`、`planner` |
| 副作用 | 今の条件をすべて消してから、送った条件を足す。一つのトランザクションで書く。仕様の `version` は変えない。変更の知らせを送る |
| 使う相手 | 画面とほかのサービスからの呼び出しは見つからなかった |

要求は `items` (必須。形は [`spec.create`](#speccreate) の受け入れ条件と同じ)。`id` を送ると、その番号で保存する。省けば新しい番号になる。
作成時刻は差し替えの時刻に変わる。応答は `{ acceptance }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `expression_required_for_non_manual` | `level` が `manual` 以外で、`expression` が無いか空 | 不可 | 式を足す |
| 404 | `not_found` | 仕様が無い、消した、別の project | 不可 | 一覧を読み直す |
| 400 | `acceptance_id_duplicated` | 同じ `id` が二度ある。元の条件は残る | 不可 | `id` を直す |
| 409 | `acceptance_id_taken` | ほかの仕様の条件が、その `id` を使っている。元の条件は残る | 不可 | `id` を省くか、変える |
| 409 | `reference_conflict` | 受け入れの結果がある条件を消す。元の条件は残る | 不可 | 結果のある条件は差し替えられない |

| 入力・状況 | 期待結果 |
|---|---|
| `items: []` | 条件がすべて無くなる |
| `level: "assertion"` で式を省く | 400。元の条件は残る |

## domain.list

| 項目 | 内容 |
|---|---|
| 目的 | ドメインを名前の順に読む |
| 口 | `GET …/domains` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

要求の項目は無く、頁も無い。応答は `{ items }` で、全件を返す。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| ドメインが無い | `items` は空 |

## domain.read

| 項目 | 内容 |
|---|---|
| 目的 | ドメイン一つと、親から受け継いだ必須の属性を読む |
| 口 | `GET …/domains/{did}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | 画面とほかのサービスからの呼び出しは見つからなかった |

応答は `{ domain, resolved_required_attrs }`。`resolved_required_attrs` は、自分を含めて 16 段までの親の `requiredAttrs` を重ねた配列で、
同じ `name` は子の値が勝つ。親がたどれなくなるか輪になれば、そこで止める。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | ドメインが無い、別の project | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 親が `hp`、子が `hp` と `mp` を持つ | 子の `hp` と `mp` の 2 件 |

## domain.create

| 項目 | 内容 |
|---|---|
| 目的 | ドメインを、必要なら分類と価値の定義を付けて登録する |
| 口 | `POST …/domains` |
| 認可 | `owner`、`planner` |
| 副作用 | ドメインを一つ足す。変更の知らせを送る |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `name` | 文字列 | 必須 | 1〜200 字。project の中で一意 |
| `description` | 文字列か null | 任意 | 2000 字まで |
| `color` | 文字列 | 任意 | `#` と 16 進の 6 文字。既定 `#888888` |
| `icon` | 文字列か null | 任意 | 80 字まで |
| `parent_id` | 文字列か null | 任意 | 同じ project のドメイン。空文字は確かめずに通す |
| `max_count` | 整数か null | 任意 | 1 以上 |
| `required_attrs` | `{ name (1 字以上), type ("string"、"number"、"boolean"、"enum"), default?, enum?:文字列[] }[]` | 任意 | 件数の上限は無い。既定 `[]` |
| `anatomia_domain` | 文字列か null | 任意 | 1〜120 字。Anatomia にあるかは確かめない |
| `definition` | `{ kind ("core"、"business"), value (前後の空白を除いて 1〜4000 字) }` | 任意 | 付けると `definitionRevision` は 1、省くと 0 |

応答は 201 `{ domain }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `domain_not_available` | 親が無い、別の project のもの | 不可 | 親を選び直す |
| 409 | `domain_name_exists` | 同じ名前がある | 不可 | 名前を変える |
| 409 | `already_exists` | 同じ名前を同時に登録した | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| `definition` に `business` を付ける | 201。`definitionKind` は `business`、`definitionRevision` は 1 |
| 同じ名前を送る | 409。ドメインは一つ |

## domain.update

| 項目 | 内容 |
|---|---|
| 目的 | ドメインの名前、色、親、Anatomia との対応などを書き換える |
| 口 | `PATCH …/domains/{did}` |
| 認可 | `owner`、`planner` |
| 副作用 | 送った項目だけを書く。`definitionRevision` は変えない。変更の知らせを送る |
| 使う相手 | `browser` (`anatomia_domain` だけを送る) |

要求は [`domain.create`](#domaincreate) の `definition` 以外の項目で、すべて任意。`definition` は捨てる。分類と価値は
[`domain.definition.update`](#domaindefinitionupdate) で変える。版の番号を取らないので、後から書いた方が残る。応答は `{ domain }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `domain_parent_self` | 自分を親にした | 不可 | 親を選び直す |
| 400 | `domain_not_available` | 親が無い、別の project のもの | 不可 | 親を選び直す |
| 404 | `not_found` | ドメインが無い、別の project | 不可 | 一覧を読み直す |
| 409 | `already_exists` | 名前がほかのドメインと同じ | 不可 | 名前を変える |

自分を親にすることだけを拒み、二つ以上のドメインでできる輪は確かめない。

| 入力・状況 | 期待結果 |
|---|---|
| `{ "anatomia_domain": null }` | 対応が外れる。ほかの項目は変わらない |
| 自分の番号を `parent_id` に送る | 400。何も変わらない |

## domain.delete

| 項目 | 内容 |
|---|---|
| 目的 | 使っていないドメインを消す |
| 口 | `DELETE …/domains/{did}` |
| 認可 | `owner`、`planner` |
| 副作用 | 行を消す (戻せない)。所属の行も消える。仕様の対象と、子の `parentId` は、消したドメインを指したまま残る。変更の知らせを送る |
| 使う相手 | 画面とほかのサービスからの呼び出しは見つからなかった |

応答は `{ "ok": true }`。ドメインが無くても、別の project のものでも同じ応答になる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 409 | `reference_conflict` | そのドメインのオブジェクトがある (消したものを含む) | 不可 | オブジェクトを別のドメインへ移す。消したオブジェクトは移せない |

| 入力・状況 | 期待結果 |
|---|---|
| オブジェクトの無いドメインを消す | 200。一覧から消える |
| オブジェクトが一つあるドメインを消す | 500。何も変わらない |

## domain.definition.list

| 項目 | 内容 |
|---|---|
| 目的 | ドメインの定義の画面に要る物を、一度に読む |
| 口 | `GET …/domain-definitions` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

要求の項目は無く、頁も無い。どの配列も全件を返し、並びは決まらない。固有のエラーは無い。

| 項目 | 型 | 内容 |
|---|---|---|
| `items` | ドメインの行の配列 | すべてのドメイン |
| `scenes` | `{ id, name }[]` | 消していないシーン |
| `requirements` | `{ id, code, title }[]` | 消していない仕様 |
| `links` | `{ specId, domainId }[]` | 仕様とドメインの結び付き |
| `memberships` | `{ coreId, businessId }[]` | コアとビジネスの所属。両方の分類が今もその通りの物だけ |

| 入力・状況 | 期待結果 |
|---|---|
| 所属の後にコアの分類を `business` に変える | その所属は `memberships` に出ない |

## domain.definition.update

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | ドメインの分類、価値、出るシーン、Anatomia との対応を、読んだ時の番号を添えて保存する |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | あり。ドメインの定義を書き、番号を 1 上げる。変更の知らせを送る |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 315000。`after` でつながる単位の上限 (300 + 5 秒) に、終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `true`。再起動の後は `failed` (`interrupted`) で終える。`save` が済んだかどうかは、定義の番号で分かる |
| `cancel` | `cooperative`。`save` を始めた後は止めない |
| 同時に進める数 | ドメインごとに 1 |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project`、`domain` | Id | 必須 | 登録済みの project と、そのドメイン |
| `kind` | 文字列 | 必須 | `core`、`business` |
| `value` | 文字列 | 必須 | 前後の空白を除いて 1〜4000 字 |
| `sceneIds` | Id の配列 | 必須 | 0〜200 件。重ならず、消していないシーン |
| `anatomiaDomain` | 文字列か null | 必須 | 1〜120 字。null なら対応を外す |
| `expectedRevision` | 整数 | 必須 | 0〜2147483646。読んだ時の `definitionRevision` |

### チェーンの形

```text
domain-definition
├─ code-domains                       Anatomia の一覧を確かめる (anatomiaDomain が null でないときだけ)
└─ save          after code-domains   定義を保存する (code-domains が無ければ、すぐ始める)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `code-domains` | - | 必須 | なし (名前があることを確かめるだけ) | 共通の理由と、一覧に名前が無いときの `anatomia-domain-missing` (再試行不可) | `An` | 計っていない。上限 300 秒 |
| `save` | `code-domains` | 必須 | なし (根の `data` と同じ) | `definition-changed` (再試行不可。待つ間に番号が進んだか、シーンが消えた)。副作用は `none` | 自分 | DB の書き込み。上限 5 秒 |

- 深さは自分の分で 2。単位の数は最大 10 (根 1、`code-domains` とその下で 8、`save` 1)。
- 確定前の途中の結果は無い。`code-domains` が成功しても、まだ保存していない。
- 番号、シーン、分類の確認は受付の前に済ませ、合わなければ要求を拒否する。

### 応答とエラー

`data` は `succeeded` のときだけ入れ、`{ revision }` (保存した後の番号)。拒否は [チェーンの共通の code](api/README.md#チェーンの-api) を使う。
番号の違いと、分類が未定義のドメインに新しい対応を付ける要求は `PF_CONFLICT`、使えないシーンは `PF_INVALID_ARGUMENT` とする。
根の失敗は `child-failed`。

### 状態と受け入れケース

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| 未定義 (番号 0) | 保存。`anatomiaDomain` が null か、今の対応と同じ | 定義を書く | `core` か `business`、番号 1 | `{ revision: 1 }` | 同じ番号の二度目は `PF_CONFLICT` |
| 未定義 | 保存。新しい対応を付ける | 無し | 変更なし | `PF_CONFLICT` | 先に、分類と価値だけを保存する |
| `core`、`business` | 保存。番号が同じ | 定義を書き、番号を 1 上げる | 送った分類 | `{ revision }` | 読み直して出し直す |
| `core`、`business` | 保存。番号が違う | 無し | 変更なし | `PF_CONFLICT` | 読み直す |

未定義へ戻す操作は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| `anatomiaDomain` が null | `code-domains` は作られず、1 秒以内に `succeeded` |
| Anatomia の答えに 20 秒かかる | 1 秒で `pending`。`code-domains`、`save` の順に push で届き、根が `succeeded` になる |
| Anatomia が止まっている | `code-domains` は `anatomia-unreachable` で `failed`、`save` は `skipped`。定義は変わらない |
| Anatomia を待つ間に、別の人が保存する | `save` は `definition-changed` で `failed`。別の人の内容が残る |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `PUT …/domain-definitions/{did}`。本文は要求の表の `project` と `domain` 以外で、知らない項目は拒否する。Anatomia の答えを 15 秒まで待ってから `{ revision }` を返す |
| 今のエラー | 400 `bad_domain_definition`、`scene_not_available`、`anatomia_domain_not_found`、`bad_anatomia_repo`、404 `domain_not_found`、`anatomia_project_not_found`、409 `domain_definition_revision_conflict`、`define_domain_before_anatomia_link`、`anatomia_repo_unset`、`domain_definition_changed_or_scene_unavailable`、429 `anatomia_busy`、502 `anatomia_unreachable`、`anatomia_failed`、`anatomia_bad_payload`、503 `anatomia_unconfigured` |
| 今の相手 | 画面 (`web/src/lib/domain-definitions-api.ts` の `save`) |
| 変わること | Anatomia を待つ間も `pending` が見え、502 と 503 は単位の失敗として届く |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## domain.membership.add

| 項目 | 内容 |
|---|---|
| 目的 | コアドメインに、ビジネスドメインをまとめて所属させる |
| 口 | `POST …/domain-definitions/{did}/business-domains` |
| 認可 | `owner`、`planner` |
| 副作用 | 所属を一つのトランザクションで足す。ほかの所属と親子は変えない。変更の知らせを送る |
| 使う相手 | `browser` |
| 要求の大きさ | 16 KiB |

`{did}` はコアドメイン。要求は `businessIds` (必須。1〜200 字の文字列を 1〜100 件) だけで、知らない項目は拒否する。同じ番号の重なりは
一つとして扱う。応答は `{ "assigned": true }` で、すでに所属していても同じ。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `business_selection_required` | 要求の形が違う、件数が範囲の外 | 不可 | 要求を直す |
| 404 | `project_not_found` | project が消されている | 不可 | project を確かめる |
| 409 | `business_domain_not_available` | `{did}` が `core` でない、相手が `business` でない、どれかが無い | 不可 | 定義を読み直す |
| 409 | `domain_relation_cycle` | 所属と親子を合わせて輪になる | 不可 | 選び直す |

| 入力・状況 | 期待結果 |
|---|---|
| ビジネスドメイン 2 件を、同じ要求で二度送る | 二度とも 200。所属は 2 件 |
| 2 件のうち 1 件がコアドメイン | 409。どちらも所属しない |

## domain.membership.add-one

| 項目 | 内容 |
|---|---|
| 目的 | コアドメインに、ビジネスドメインを一つ所属させる (前からの口) |
| 口 | `POST …/domain-definitions/{did}/business-domains/{bid}` |
| 認可 | `owner`、`planner` |
| 副作用 | [`domain.membership.add`](#domainmembershipadd) と同じ。変更の知らせの対象は `{bid}` になる |
| 使う相手 | 呼び出しは見つからなかった (画面のクライアントに定義だけがある) |

本文は読まない。応答とエラーは `domain.membership.add` と同じ (400 を除く)。所属を外す口は無い。

| 入力・状況 | 期待結果 |
|---|---|
| すでに所属しているビジネスドメイン | 200。変わらない |

## domain.requirement.update

| 項目 | 内容 |
|---|---|
| 目的 | 定義済みのドメインと仕様の結び付きを、付けるか外す |
| 口 | `PUT …/domain-definitions/{did}/requirements/{sid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 仕様の対象 (`kind` が `domain`) を一つ足すか消す。仕様の `version` は変えない。変更の知らせを送る |
| 使う相手 | `browser` |

要求は `linked` (真偽、必須) だけを見る。応答は `{ linked }`。最後のドメインを外した仕様は、ドメインの無い仕様として残る。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `linked_boolean_required` | `linked` が真偽でない | 不可 | 要求を直す |
| 404 | `domain_or_requirement_not_found` | ドメインか仕様が無い、別の project | 不可 | 定義を読み直す |
| 409 | `define_domain_before_requirement_link` | ドメインの分類が未定義 | 不可 | 先に定義を保存する |

| 入力・状況 | 期待結果 |
|---|---|
| `linked: true` を二度送る | 二度とも 200。結び付きは一つ |
| 分類が未定義のドメインを指す | 409。何も変わらない |

## domain.proposal.material.read

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | ビジネスドメインを提案する前に、登録済みのドメインと資料、必要なら Anatomia にだけあるドメインを読む |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | なし |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 310000。`after` でつながる単位の上限 (5 + 300 秒) に、余裕の 5 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `false`。副作用が無いので、失われたら新しいチェーンで読み直す |
| `cancel` | `cooperative` |
| 同時に進める数 | project ごとに 2 |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `includeAnatomia` | 真偽 | 必須 | 真なら、Anatomia の一覧と照らし合わせる |

### チェーンの形

```text
domain-material
├─ registered                       登録済みのドメインと資料を読む
└─ code-domains   after registered  Anatomia にだけあるドメインを返す (includeAnatomia が真のときだけ)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `registered` | - | 必須 | `domains:{ id, name, kind ("core"、"business"、null), value, description, anatomiaDomain }[] (500 件まで), specs:整数, fragments:整数` | `material-too-large` (再試行不可。仕様、未処理の断片、ドメインのどれかが 500 件を超える。今はドメインの数を確かめない) | 自分 | DB の読み取り。上限 5 秒 |
| `code-domains` | `registered` | 必須 | `unregistered:{ name, description }[]`。名前か対応の名前が登録済みの物を除く | 共通の理由 | `An` | 計っていない。上限 300 秒 |

- 深さは自分の分で 2。単位の数は最大 10 (根 1、`registered` 1、`code-domains` とその下で 8)。
- `registered` の結果は、`code-domains` を待たずに見せてよい。
- 名前は、NFKC に直し、前後の空白を除き、小文字にして比べる。

### 応答とエラー

`data` は `{ domains:整数, unregistered:整数 か null }`。`includeAnatomia` が偽なら `unregistered` は null。中身は `trace` で受け取る。
拒否は [チェーンの共通の code](api/README.md#チェーンの-api) を使い、根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| `includeAnatomia` が偽 | `registered` だけで、1 秒以内に `succeeded` |
| Anatomia の答えに 10 秒かかる | 1 秒で `pending`。登録済みのドメインは入っている。未登録の一覧が push で届き、根が `succeeded` になる |
| project に Anatomia の repo が無い | `code-domains` は `anatomia-repo-unset` で `failed`、根は `failed`。`registered` の結果は残る |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `GET …/domain-proposals`。`includeAnatomia=true` のときだけ Anatomia を待つ (`true` 以外の値は偽)。応答は `{ material: { registered[], unregistered[], sources: { ref, content }[], includesAnatomia } }` で、仕様の題と説明、未処理の断片の全文を含む |
| 今のエラー | 400 `bad_anatomia_repo`、404 `project_not_found`、`anatomia_project_not_found`、409 `anatomia_repo_unset`、413 `reconstruction_material_too_large`、429 `anatomia_busy`、502 `anatomia_unreachable`、`anatomia_failed`、`anatomia_bad_payload`、503 `anatomia_unconfigured` |
| 今の相手 | 画面 (`web/src/components/domain-definitions/DomainProposalPanel.tsx`) |
| 変わること | 登録済みの一覧が先に見える。資料の全文 (`sources`) は返さない。画面は今、この応答の `sources` を使っていない |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## domain.proposal.compose

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面が、仕様と断片、必要なら Anatomia から、まだ無いビジネスドメインの候補を LLM に作らせる |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | なし。候補は保存しない。登録は [`domain.create`](#domaincreate) を人の操作で呼ぶ。資料の全文は LLM へ送る |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 435000。`after` でつながる単位の上限 (5 + 300 + 125 秒) に、余裕の 5 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `false`。副作用が無い。再起動で候補は失われるので、新しいチェーンで作り直す |
| `cancel` | `cooperative`。`candidates` では LLM の子プロセスを止める |
| 同時に進める数 | project ごとに 1 (今と同じ)。LLM を待つチェーンは、[`spec.structure.compose`](spec-structure.md#specstructurecompose) と合わせてサービス全体で 4 |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `includeAnatomia` | 真偽 | 必須 | 真なら、Anatomia にだけあるドメインも資料に入れる |

### チェーンの形

```text
domain-proposal
├─ registered                         登録済みのドメインと資料を読む
├─ code-domains   after registered    Anatomia にだけあるドメインを返す (includeAnatomia が真のときだけ)
└─ candidates     after code-domains  ビジネスドメインの候補を返す (LLM。code-domains が無ければ registered を待つ)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `registered` | - | 必須 | [`domain.proposal.material.read`](#domainproposalmaterialread) と同じ | `core-domain-required` (再試行不可。比べるコアドメインが無い)、`material-too-large` | 自分 | DB の読み取り。上限 5 秒 |
| `code-domains` | `registered` | 必須 | 同上 | 共通の理由 | `An` | 計っていない。上限 300 秒 |
| `candidates` | `code-domains` か `registered` | 必須 | 下の表 | [LLM の共通の理由](api/README.md#チェーンの-api) と `material-too-large` (再試行不可。資料が 180,000 字を超える)。候補が登録済みの名前、重なった名前、無い出典、コアでない相手を使えば `llm-bad-output`。残る副作用は `none` | 自分 (`claude` の子プロセス) | 計っていない。上限 120 秒 + 後始末 5 秒 |

`candidates` の `result`:

| 項目 | 型 | 内容 |
|---|---|---|
| `candidates` | 配列 (50 件まで) | `name` (1〜200 字)、`responsibility` と `value` (1〜2000 字)、`sourceRefs` (1〜100 件)、`coreComparisons` (1〜50 件の `{ coreId, relationship (1〜2000 字), difference (1〜2000 字) }`) |
| `sources` | `{ ref, excerpt:文字列 (400 字まで) }[]` | 候補が挙げた出典だけ。`ref` は `spec:<Id>`、`fragment:<Id>`、`anatomia:<名前>` |

- 深さは自分の分で 2。単位の数は最大 11 (根 1、`registered` 1、`code-domains` とその下で 8、`candidates` 1)。
- LLM の出力は 100,000 字までで、超えたら `llm-failed`。
- 候補は案である。同じ意味で名前だけが違う物は機械では見分けられないので、人が確かめてから登録する。
- LLM と Anatomia を待つ間は、DB の接続を持たない。

### 応答とエラー

`data` は `succeeded` のときだけ入れ、`{ candidates:整数 }`。根拠のある候補が無ければ 0 で、失敗ではない。
拒否は [チェーンの共通の code](api/README.md#チェーンの-api) を使い、根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| `candidates` の代役が 0.1 秒で答える | `succeeded` の応答一つ。push は無い |
| LLM に 30 秒かかる | 1 秒で `pending`。登録済みのドメインは入っている。候補が push で届き、根が `succeeded` になる。ドメインは増えない |
| コアドメインが無い | `registered` は `core-domain-required` で `failed`、残りは `skipped`。Anatomia も LLM も呼ばない |
| LLM が、登録済みの名前を候補にする | `candidates` は `llm-bad-output` で `failed`。登録済みの一覧は残る |
| 同じ project で二つ目を出す | `CHAIN_BUSY`。一つ目は続く |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/domain-proposals`。本文は `{ "includeAnatomia": 真偽 }` だけで、1 KiB まで。LLM が終わるまで答えず、`{ material, candidates }` を 200 で返す。`material` は `GET` と同じ形で、資料の全文を含む |
| 今のエラー | 400 `invalid_domain_proposal_input`、`bad_anatomia_repo`、404 `project_not_found`、`anatomia_project_not_found`、409 `core_domain_required`、`anatomia_repo_unset`、413 `reconstruction_material_too_large`、`domain_material_too_large`、429 `domain_proposal_busy`、`llm_busy`、`anatomia_busy`、502 `invalid_domain_proposal`、`llm_generation_failed`、`llm_generation_too_large`、`anatomia_unreachable`、`anatomia_failed`、`anatomia_bad_payload`、503 `llm_writer_unavailable`、`anatomia_unconfigured`、504 `llm_generation_timeout` |
| 今の相手 | 画面 (`web/src/components/domain-definitions/DomainProposalPanel.tsx`) |
| 変わること | 登録済みの一覧と Anatomia の一覧が、候補より先に見える。コアの有無を Anatomia より先に確かめる。資料の全文は返さず、候補の出典だけを短く返す |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## anatomia.domain.list

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | Anatomia のドメインの一覧と、Praeforma のドメインごとの一致と候補を読む |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project のメンバー (全役割) の利用者の証明 |
| 副作用 | なし |
| 使う相手 | `browser` (突き合わせの画面と、定義の画面の候補) |
| `waitMs` | 1000 |
| `timeoutMs` | 310000。`after` でつながる単位の上限 (300 + 5 秒) に、余裕の 5 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `false`。副作用が無い |
| `cancel` | `cooperative` |
| 同時に進める数 | project ごとに 2 |

### 要求

`project` (Id、必須) だけ。

### チェーンの形

```text
code-domain-list
├─ code-domains                      Anatomia のドメインの一覧を返す
└─ matches       after code-domains  Praeforma のドメインとの一致を返す
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `code-domains` | - | 必須 | `domains:{ name, description:文字列 か null, implementors:整数 }[]` (500 件まで。名前順) | 共通の理由 | `An` | 計っていない。上限 300 秒 |
| `matches` | `code-domains` | 必須 | `matches:{ domain:Id, name, anatomiaDomain:文字列 か null, linked:真偽, exact:文字列 か null, candidates:文字列[] (5 件まで) }[]` (500 件まで) | `material-too-large` (再試行不可。Praeforma のドメインが 500 件を超える) | 自分 | DB の読み取り。上限 5 秒 |

- 深さは自分の分で 2。単位の数は最大 10 (根 1、`code-domains` とその下で 8、`matches` 1)。
- 対応を付けたドメインは、Anatomia にその名前が今もあるかを確かめず、対応の値を `exact` に入れる。
- 対応の無いドメインは、小文字にした名前の一致、次に空白と `_` を `-` に直した名前の一致を `exact` とする。無ければ、名前の一部の一致、
  説明に名前を含む物の順に、候補を 5 件まで出す。

### 応答とエラー

`data` は `{ repo, domains:整数, matches:整数 }`。拒否は [チェーンの共通の code](api/README.md#チェーンの-api) を使い、根の失敗は
`child-failed`。

### 状態と受け入れケース

固有の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| Anatomia がすぐ答える | 1 秒以内に `succeeded`。push は無い |
| Anatomia が解析から始め、40 秒かかる | 1 秒で `pending`。一覧、一致の順に push で届く (今は 15 秒で 502 になる) |
| Anatomia に、その repo の登録が無い | `code-domains` は `refused` で `failed`、`matches` は `skipped` |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `GET …/anatomia/domains`。Anatomia の `GET /api/projects/{repo}/domain-view` を 15 秒まで待ち、`{ repo, catalog: { name, description, implementorCount }[], matches: { domain_id, name, anatomia_domain, linked, exact, candidates[] }[] }` を返す |
| 今のエラー | 400 `bad_anatomia_repo`、404 `anatomia_project_not_found`、409 `anatomia_repo_unset`、429 `anatomia_busy`、502 `anatomia_unreachable`、`anatomia_failed`、`anatomia_bad_payload`、503 `anatomia_unconfigured` |
| 今の相手 | 画面 (`web/src/lib/screen-flow-api.ts` の `anatomiaDomains`、`web/src/lib/domain-definitions-api.ts` の `catalog`) |
| 変わること | 解析が走っても、失敗にせずに待てる。項目名は表のとおりに変わる |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## anatomia.domain.match

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | Anatomia と名前が一致するドメインに、まとめて対応を付ける |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | あり。対応の無いドメインに `anatomiaDomain` を書く。付いている対応は変えない |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 315000。`after` でつながる単位の上限 (300 + 5 秒) に、終わりの記録の 10 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `true`。再起動の後は `failed` (`interrupted`) で終える。出し直しても、付いた対応は変わらない |
| `cancel` | `cooperative`。`link` を始めた後は止めない |
| 同時に進める数 | project ごとに 1 |

### 要求

`project` (Id、必須) だけ。

### チェーンの形

```text
domain-match
├─ code-domains                      Anatomia のドメインの一覧を読む
└─ link          after code-domains  名前が一致した物に対応を付ける
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `code-domains` | - | 必須 | `domains:整数` | 共通の理由 | `An` | 計っていない。上限 300 秒 |
| `link` | `code-domains` | 必須 | `linked:{ domain:Id, anatomiaDomain }[]` | なし。一つのトランザクションで書き、書く時にも対応が無いことを確かめる | 自分 | DB の書き込み。上限 5 秒 |

- 深さは自分の分で 2。単位の数は最大 10 (根 1、`code-domains` とその下で 8、`link` 1)。
- 一致の決め方は [`anatomia.domain.list`](#anatomiadomainlist) の `exact` と同じ。候補だけのドメインには付けない。

### 応答とエラー

`data` は `{ linked:整数 }`。一致が無ければ 0 で、失敗ではない。拒否は [チェーンの共通の code](api/README.md#チェーンの-api) を使い、
根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| すぐ終わる | 1 秒以内に `succeeded`。付けた物が `linked` に入る |
| Anatomia の答えに 20 秒かかる | 1 秒で `pending`。その後 `link` の結果が push で届く |
| Anatomia が止まっている | `code-domains` は `anatomia-unreachable` で `failed`、`link` は `skipped`。対応は変わらない |
| 終わった後にもう一度出す | `succeeded`、`linked` は 0 |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/anatomia/match`。本文は読まない。応答は `{ linked: { domain_id, anatomia_domain }[] }`。対応は一件ずつ書き、途中で失敗すると、そこまでの分が残る |
| 今のエラー | [`anatomia.domain.list`](#anatomiadomainlist) と同じ |
| 今の相手 | 画面 (`web/src/lib/screen-flow-api.ts` の `anatomiaMatch`) |
| 変わること | まとめて書くので、途中の状態が残らない |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## anatomia.scene.list

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | Anatomia が見つけたシーンを、登録の候補として読む。意味は [anatomia-scene-proposals.md](../feature/anatomia-scene-proposals.md) |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project のメンバー (全役割) の利用者の証明 |
| 副作用 | なし。登録は `POST …/layouts` を人の操作で呼ぶ |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 310000。`after` でつながる単位の上限 (300 + 5 秒) に、余裕の 5 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `false`。副作用が無い |
| `cancel` | `cooperative` |
| 同時に進める数 | project ごとに 2 |

### 要求

`project` (Id、必須) だけ。

### チェーンの形

```text
scene-proposals
├─ code-scenes                      Anatomia のシーンを読む
└─ proposals     after code-scenes  登録の候補を返す
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `code-scenes` | - | 必須 | `basis:"canonical" か "derived", total:整数` | 共通の理由 | `An` | 計っていない。上限 300 秒 |
| `proposals` | `code-scenes` | 必須 | 下の表の配列。500 件まで。超えた分は数を `omitted` に入れる | なし | 自分 | DB の読み取り。上限 5 秒 |

| 候補の項目 | 型 | 内容 |
|---|---|---|
| `scene`、`label`、`kind`、`origin` | 文字列 | Anatomia の番号、名前 (注釈の名前が先)、種別 (既定 `scene`)、由来 (既定 `static-code`) |
| `suggestedKind` | 文字列 | 種別から決めた初めの値。`ui-2d`、`world-2d`、`world-3d` |
| `evidence` | `{ path, startLine, endLine, detector, reason }` か null | 見つけた場所と理由 |
| `description` | 文字列か null | Anatomia の注釈の説明 |
| `registeredLayout` | Id か null | すでに登録したシーン |

- 深さは自分の分で 2。単位の数は最大 10 (根 1、`code-scenes` とその下で 8、`proposals` 1)。
- 消えた印の付いたシーンと、番号の無い物は除き、同じ番号は一つにまとめる。登録済みは後ろに、その中では名前の順に並べる。
- `basis` が `derived` でも候補は使ってよい。保存済みの記録が古いか無いときに、今のコードから導いた物であることを画面に出す。

### 応答とエラー

`data` は `{ repo, basis, proposals:整数, omitted:整数 }`。拒否は [チェーンの共通の code](api/README.md#チェーンの-api) を使い、
根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| Anatomia がすぐ答える | 1 秒以内に `succeeded`。登録済みのシーンには `registeredLayout` が入る |
| Anatomia の答えに 10 秒かかる | 1 秒で `pending`。候補が push で届く |
| Anatomia の答えが決めた形でない | `code-scenes` は `anatomia-bad-result` で `failed`、`proposals` は `skipped`。空の一覧にはしない |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `GET …/anatomia/scene-proposals`。Anatomia の `GET /api/projects/{repo}/scenes` を 15 秒まで待ち、`{ repo, stale, stale_reasons[], proposals[] }` を返す。候補の項目は `scene_id`、`label`、`kind`、`origin`、`suggested_kind`、`evidence { path, start_line, end_line, detector, reason }`、`description`、`registered_layout_id`。件数の上限は無い |
| 今のエラー | [`anatomia.domain.list`](#anatomiadomainlist) と同じ |
| 今の相手 | 画面 (`web/src/components/registration/SceneProposals.tsx`) |
| 変わること | 項目名は表のとおりに変わる。件数の上限が付く |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## object.list

| 項目 | 内容 |
|---|---|
| 目的 | オブジェクトを名前の順に読む |
| 口 | `GET …/objects` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

`limit`、`offset` は共通の決まりのとおり。`domain` にドメインの番号を付けると、そのドメインの物だけを返す。応答は
`{ items, total, limit, offset }` で、`total` は絞り込みに当たる全体の件数。並びは名前の順で、同じ名前なら `id` の順。
画面は `limit=200` で、`total` まで読む。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 60 件ある project で、何も付けずに読む | 50 件と `total: 60` |
| 無いドメインの番号を `domain` に付ける | 200。`items` は空 |

## object.read

| 項目 | 内容 |
|---|---|
| 目的 | オブジェクト一つと、その属性を読む |
| 口 | `GET …/objects/{oid}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | 画面とほかのサービスからの呼び出しは見つからなかった |

応答は `{ object, attrs }`。`attrs` は属性の行の配列で、並びは決まらない。**`value` が JSON として読める文字列なら、読んだ後の値で返る**
(文字列 `"10"` を保存すると、数の 10 になる)。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | オブジェクトが無い、消した、別の project | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 属性の無いオブジェクト | `attrs` は空 |

## object.create

| 項目 | 内容 |
|---|---|
| 目的 | オブジェクトを一つ登録する |
| 口 | `POST …/objects` |
| 認可 | `owner`、`planner` |
| 副作用 | オブジェクトを一つ足す |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `domain_id` | 文字列 | 必須 | 同じ project のドメイン |
| `label` | 文字列 | 必須 | 1〜200 字 |
| `description` | 文字列か null | 任意 | 前後の空白を除いて 4000 字まで |
| `placeholder_shape` | 文字列 | 任意 | 40 字まで。既定 `cube`。決めた値かどうかは確かめない |
| `placeholder_color` | 文字列 | 任意 | `#` と 16 進の 6 文字。既定 `#888888` |
| `placeholder_image_asset_id`、`parent_object_id` | 文字列か null | 任意 | 同じ project の素材とオブジェクトの番号 |

応答は 201 `{ object }`。同じ要求を二度送ると、二つできる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `domain_not_available` | ドメインが無い、別の project のもの | 不可 | ドメインを選び直す |

| 入力・状況 | 期待結果 |
|---|---|
| `domain_id` と `label` だけを送る | 201。形は `cube`、色は `#888888` |

## object.update

| 項目 | 内容 |
|---|---|
| 目的 | オブジェクトの名前、説明、ドメイン、仮の見た目、親を書き換える |
| 口 | `PATCH …/objects/{oid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 送った項目だけを書く |
| 使う相手 | 画面とほかのサービスからの呼び出しは見つからなかった |

要求は [`object.create`](#objectcreate) の項目で、すべて任意。版の番号を取らないので、後から書いた方が残る。応答は `{ object }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `domain_not_available` | ドメインが無い、別の project のもの | 不可 | ドメインを選び直す |
| 404 | `not_found` | オブジェクトが無い、消した、別の project | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| `{ "description": null }` | 説明が消える。ほかは変わらない |
| 別の project のドメインを送る | 400。何も変わらない |

## object.delete

| 項目 | 内容 |
|---|---|
| 目的 | オブジェクトを一覧と詳細から外す |
| 口 | `DELETE …/objects/{oid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 消した時刻を書く。行、属性、シーンの配置、仕様の対象は残る |
| 使う相手 | 画面とほかのサービスからの呼び出しは見つからなかった |

応答は `{ "ok": true }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | オブジェクトが無い、すでに消した、別の project | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ物を二度消す | 二度目は 404 |

## object.attribute.replace

| 項目 | 内容 |
|---|---|
| 目的 | オブジェクトの属性を差し替える |
| 口 | `PUT …/objects/{oid}/attrs` |
| 認可 | `owner`、`planner` |
| 副作用 | 今の属性をすべて消してから、送った属性を足す。一つのトランザクションで書く |
| 使う相手 | 画面とほかのサービスからの呼び出しは見つからなかった |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `attrs` | `{ key, value }[]` | 必須 | 件数の上限は無い。`[]` なら、すべて外す |
| `attrs[].key` | 文字列 | 必須 | 1〜80 字。重ならない |
| `attrs[].value` | null 以外の何でも | 必須 | ドメインの `required_attrs` と合うかは確かめない |

応答は `{ attrs }` で、差し替えた後の行を返す。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | `attrs` が配列でない、`key` が範囲の外 | 不可 | 要求を直す |
| 404 | `not_found` | オブジェクトが無い、消した、別の project | 不可 | 一覧を読み直す |
| 400 | `attr_value_required` | `value` が無いか null。元の属性は残る | 不可 | 値を入れる |
| 400 | `attr_key_duplicated` | 同じ `key` が二度ある。元の属性は残る | 不可 | 重なりを除く |

| 入力・状況 | 期待結果 |
|---|---|
| `hp` と `speed` があり、`hp` だけを送る | `hp` だけが残る |
| `{ "attrs": [] }` | 属性がすべて無くなる |
