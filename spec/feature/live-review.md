# ライブレビュー (仕様修正タスク)

Actio: actio:e0f41f76-b63f-4196-bc21-6c4a8f7b9583 (③a)、actio:fbe09dd1-c1e8-47c2-992d-24420f655cc3 (③c 配置の指摘と「シーンに反映」)
設計の正本: 複数リポにまたがる「ライブレビュー」設計 (2026-12-22) の §7・§8.1〜8.4・§8.6・§17.3〜17.5。この文書はそのうち Praeforma の Node 版サーバー・画面・共有コードの範囲を写す。
表: spec/schema/spec-revision-tasks.md
ブラウザ用ライブラリ (§7): Actio actio:4ad2685a-5ef2-4acf-8689-48d8683aee64、設計 §8.5 (操作は §6、入力の遮断は §5.4・§5.5、配置は §17.2)。

## 0. 位置づけ

- 動いているアプリの画面に、修正の指摘 (選択・赤ペンと注釈) を付けて Pf に送る。Pf では 1 回の提出を「仕様修正タスク」1 件として登録する。
- 既存の `object_feedback` は使わない。既存の `review-overlay` (仕様を見せる表示) とも API・表を共有しない。
- ブラウザ用のライブラリは `libraries/browser-live-review/` (§7)。C++ 版 (`native/`) へも移した (§8)。転送する構成では C++ 版が応え、Node 版は転送しない構成と C++ に繋がらないときの受け口。

## 1. データ契約 `pf-live-review/1`

検証は `shared/live-review.ts` (zod) に置き、サーバーと画面が使う。

```json
{
  "schema": "pf-live-review/1",
  "clientSubmissionId": "UUID v4",
  "createdAt": "2026-12-22T05:00:00.000Z",
  "app": { "name": "AdventureCube", "build": "1.4.0+abc123", "platform": "windows", "engine": "ergo" },
  "shots": [{ "id": "s1", "scene": { "layoutId": "…", "frameId": "f1", "name": "ホーム" },
    "viewport": { "width": 1920, "height": 1080, "scale": 1 }, "frame": 12345, "worldTime": 12.34, "paused": true,
    "image": { "contentType": "image/jpeg", "dataBase64": "…" } }],
  "annotations": [
    { "id": "a1", "shotId": "s1", "kind": "select", "note": "…", "rect": [120, 80, 2400, 300],
      "target": { "kind": "ui", "id": "hud/hp_bar", "path": "hud/hp_bar", "label": "HP Bar", "attrs": {} } },
    { "id": "a2", "shotId": "s1", "kind": "pen", "note": "…", "strokes": [[100, 200, 180, 260, 300, 240]] }
  ]
}
```

| 項目 | 決まり |
|---|---|
| 件数 | `shots` 1〜8、`annotations` 1〜64。`shots[].id` と `annotations[].id` はそれぞれ提出の中で一意。すべての `shotId` は `shots` に存在する |
| `scene` | 3 項目とも任意。`layoutId` がプロジェクトに無い (別プロジェクトの物を含む) ときは拒否せず、`layout_id = NULL` で登録して応答に `warnings: ["unknown_layout"]` を付ける。`payload` には送られた値を残す |
| `engine` | `ergo` / `web` / `unity` / `other`。`platform` は 32 文字までの小文字 (英小文字・数字・`.`・`_`・`-`) |
| `rect` | `[x, y, w, h]`、0..10000 の整数、`w > 0`・`h > 0`、`x + w ≤ 10000`・`y + h ≤ 10000`。`select` に必須 |
| `target` | `kind` は `ui` / `actor` / `object` / `dom`。`id`・`path`・`label` は各 512 文字まで。`attrs` は JSON で 2 KiB まで |
| `strokes` | 各線は `[x0, y0, x1, y1, …]` の 0..10000 の整数で、長さは偶数の 4〜1024 (2〜512 点)。`pen` に必須で 1〜32 本。1 提出の合計は 256 本・16384 点まで |
| `layout` | `kind: layout` は `target` (null 不可)・`rect` (動かす前)・`toRect` (動かした後。決まりは `rect` と同じ) が必須で、`rect` と `toRect` は違うこと。`rect` は、その部品を最初に動かす直前の境界の矩形。1 提出の中で同じ `target.id` の `layout` は 1 件まで。任意で `host: { unit, from, to }` (アプリ自身の座標系での前後。`unit` は 32 文字まで、`from` / `to` は有限の数 4 つ)。詳細は §5 |
| `note` | 0〜2000 文字。制御文字 (改行以外) は拒否 |
| `image` | 任意。`image/jpeg` / `image/png` / `image/webp`、デコード後 1 枚 1 MiB・1 提出の合計 4 MiB まで、先頭バイトが種類と一致すること |
| 本文全体 | 8 MiB まで (ルートの `bodyLimit` に明示する) |

座標は描画ビューポートに対する正規化値 (0..10000 の整数)。

## 2. API (`/api/projects/:pid/revision-tasks`)

| Method | Path | 権限 | 内容 |
|---|---|---|---|
| POST | `/` | 編集 (owner / planner / designer / programmer / reviewer) | 本文は `pf-live-review/1`。201 `{ task, replayed: false, warnings }` |
| GET | `/` | 閲覧 | `status`・`layout_id`・`limit`・`offset`。新しい順。画像と `payload` は含めない。`{ items, hasMore, counts, canEdit }` |
| GET | `/:tid` | 閲覧 | 1 件と `payload`、画像の URL の一覧 |
| GET | `/:tid/images/:shotId` | 閲覧 | 画像のバイト列。`x-content-type-options: nosniff` と `content-security-policy: default-src 'none'; sandbox` を付ける |
| PATCH | `/:tid` | 編集 | `{ expectedRevision, status?, assignee?, resolutionNote?, externalRef? }` |
| DELETE | `/:tid/images/:shotId` | 編集 | 画像だけを消す (行は残し、`data_base64` を空にして `deleted_at` を入れる) |

- **PF-LR-1 (冪等)**: 同じ `clientSubmissionId` の再送は、本文の生のバイト列の SHA-256 が同じなら 200 `{ task, replayed: true }`、違えば 409 `revision_task_event_conflict`。作成者が違う再送も 409。
- **PF-LR-2 (一括)**: タスク・画像・断片の登録は 1 つのトランザクション。途中で失敗したら何も残らない。
- **PF-LR-3 (状態)**: `open → in_progress`、`open → rejected`、`in_progress → resolved | rejected`、どの状態からも `open` へ戻せる。それ以外の遷移は 409 `revision_task_invalid_transition`。
  `resolved` / `rejected` にしたとき `resolved_at` を入れ、`open` に戻したら消す。`expectedRevision` が合わなければ 409 `revision_task_revision_conflict`。同じ状態を指定したときは遷移として扱わない (担当などだけ変える)。
- **PF-LR-4 (所属)**: `:tid` は URL のプロジェクトのものだけを返す。別プロジェクトの ID は 404。
- **PF-LR-5 (表示)**: 注釈・ラベル・`attrs` は画面でテキストとして出し、HTML として入れない。
- 画像の保存量が 1 プロジェクト 500 MiB を超える提出は、画像を保存しないで登録し `warnings: ["images_dropped_storage_full"]` を付ける。
- 管理イベントは出さない。
- 個人用モードの決まり (状態を変える要求の `Origin`) と、複数人モードの `requireAuth` / `requireRole` は変えない。
  ネイティブのクライアントと Actio は Pf の URL の origin を `Origin` に付ける。別ポートのブラウザのアプリは自分のサーバーに Pf への proxy を置く。

AI セッションなどが直接処理するとき: `GET ?status=open` → `PATCH` で `in_progress` と `assignee` → 作業 → `PATCH` で `resolved` と `resolutionNote`。
`expectedRevision` の 409 は、他の処理が先に取ったことを意味する。

## 3. 断片の登録

- タスクと同じトランザクションで `spec_fragments` に 1 件登録する。`source = 'live-review'`、`source_event_id = clientSubmissionId`、作成者は提出者。
- 本文は指摘を文章にしたもの (画像は入れない)。組み立ては `shared/live-review.ts` の `revisionTaskFragmentContent`。

```
[ライブレビュー] ホーム (AdventureCube 1.4.0+abc123)
1. [選択: HP Bar (hud/hp_bar)] HP バーをもう少し左へ
2. [赤ペン] ここの余白を詰める
仕様修正タスク: 01J…
```

- 本文は 20000 文字まで (断片の既存の上限)。各注釈は 300 文字で切り (切ったら末尾に「…」)、それでも超えるなら後ろの指摘から省いて「ほか N 件」と書く。最後の行はタスクの ID。
- タスクを `resolved` にしても、断片の実装状態は自動で変えない。

## 4. 画面 (`web/`)

- プロジェクトのタブ「仕様修正」(未対応 `open` の件数を添える)。
- 一覧: 状態で絞り込み、題名・シーン・指摘数・登録日時・担当・外部参照。
- 詳細: ショットごとに画像と指摘の一覧 (番号・種類・対象・注釈)。画像が無い (または消した) ショットだけ、構造化データから枠と線を SVG で描く。
  画像を消す操作、状態の変更、対応メモ、関連する断片と外部参照を置く。
- 注釈・ラベル・`attrs` は React のテキストとして出す (`dangerouslySetInnerHTML` を使わない)。

## 5. 配置の指摘 (`kind: layout`、設計 §17.3〜17.4)

アプリの中の配置ツールで部品を動かす (試し置き。プロセスの中の上書きだけで、アプリのファイルは書き換えない) と、確定したときに
`layout` の指摘ができる。`pf-live-review/1` のまま種類を 1 つ足す (まだどこにも配っていないので版は上げない)。決まりは §1 の表の `layout` の行。

```json
{ "id": "a3", "shotId": "s1", "kind": "layout", "note": "HP バーを左上へ寄せる",
  "target": { "kind": "ui", "id": "hud/hp_bar", "path": "hud/hp_bar", "label": "HP Bar", "attrs": { "pfId": "el_01J…" } },
  "rect": [120, 80, 2400, 300], "toRect": [60, 60, 2400, 300],
  "host": { "unit": "px", "from": [23, 9, 461, 32], "to": [12, 6, 461, 32] } }
```

- 検証は `shared/live-review.ts` (指摘の union に `layout` を足し、`rect ≠ toRect` と `target.id` の重複は提出全体の検査で見る)。
- 断片の本文の行: `N. [配置: <label>] (x, y, w, h) → (x, y, w, h) <注釈>`。数値は `host` があればそれ (小数は 2 桁に丸める)、無ければ正規化値。`label` が無ければ `path`、`id` の順。
- 詳細の画面: 画像が無いショットの SVG に、元の位置 (破線)・動かした先 (実線)・その間の矢印を描く。指摘の一覧に前後の数値と差 (Δx・Δy・Δw・Δh) を出す。
- 画面と断片の行は、知らない種類の指摘を「その他」として注釈だけ出す (後から種類が増えても壊れない)。

## 6. 「シーンに反映」(設計 §17.5)

Pf のシーンに結び付いた部品だけ、Pf の画面から人が正本 (シーンエディタの文書) へ反映できる。

| Method | Path | 権限 | 内容 |
|---|---|---|---|
| POST | `/api/projects/:pid/revision-tasks/:tid/annotations/:aid/apply-to-scene` | シーンの保存と同じ (owner / planner) | `{ expectedRevision (タスク), expectedSceneRevision }`。その指摘の `toRect` をシーンの部品の位置にする。200 `{ task, document, layoutId, elementId }` |

- 結び付きの条件: ショットの `scene.layoutId` がこのプロジェクトのシーン (保存済みの文書がある) で、`scene.frameId` がその文書のフレームで、そのフレームの部品のうち
  `dynamic.source` が `target.id` と同じ物がちょうど 1 つある。無ければ `target.attrs.pfId` が部品の `id` と同じ物。
  どれかが欠けた・2 つ以上あるときは 409 `revision_layout_not_linked`。回転・拡大などの変形が付いた部品も 409 `revision_layout_not_linked`。
- 位置の計算: `x = round(toRect.x / 10000 × frame.width)`、`y = round(toRect.y / 10000 × frame.height)`、幅と高さも同じ (ショットの `viewport` の px ではなくフレームの大きさを掛ける)。
  ショットの `viewport` とフレームの縦横比が 1% を超えて違えば 409 `revision_layout_aspect_mismatch`。
- 順序と一括: (1) タスクの行をロックして `expectedRevision` と `layout_applied` を確かめる → (2) シーンを読み、`expectedSceneRevision` と結び付きを確かめ、
  変えた後の文書を既存の検査 (`sceneSaveSchema`) に通す → (3) シーンを書く (`persistSceneStatement`。`persistScene` と同じ compare-and-swap を呼び出し側のトランザクションで流す形) →
  (4) タスクの `layout_applied` を書き、タスクの `revision` を 1 足す。この 4 つを 1 つのトランザクション (`runDualSteps`) で行う。
  `assertSceneLayerReferences` は非同期の検査なので、トランザクションの前に同じ revision の文書で行う (動かすだけでレイヤーは変わらず、(2) の revision の照合で同じ文書を書くことが保証される)。
- 応答のコード: 指摘が無い 404 `revision_annotation_not_found`、`layout` でない 400 `revision_annotation_not_layout`、タスクの revision 違い 409 `revision_task_revision_conflict`、
  シーンの revision 違い 409 `scene_revision_conflict`、変えた後の文書が検査を通らない 400 `invalid_scene`。いずれもシーンもタスクも変えない。
- C++ 構成 (シーンの書き込みを C++ へ転送している構成。`sceneWritesForwarded`): Node からは同じトランザクションにできないので、C++ 版へ移すまで 409 `revision_layout_apply_unavailable` を返し、画面にその理由を出す。
- 詳細の取得 (`GET /:tid`) は `layoutLinks` (指摘ごとの結び付き、または理由) と `canApplyLayout` (owner / planner かつ C++ 構成でない) を返す。画面は結び付いた指摘にだけボタンを出し、それ以外は理由を出す。
- **PF-LR-6**: 反映は人が押したときだけ。提出・状態の変更・Actio への登録では起きない。
- **PF-LR-7**: シーンの文書は既存の保存と同じ道 (`persistScene` と同じ文、`expected_revision`) で書く。合わなければ 409 で、シーンもタスクも何も変えない。
  監査 (`scene.save`) に `source: 'revision-task'`・タスクと指摘の ID (`taskId`・`annotationId`) と部品の ID を残す。
- **PF-LR-8**: 反映した指摘を、タスクの `layout_applied` (JSON: 指摘の ID・シーンの revision・時刻・人) に記録する。同じ指摘の 2 回目は 409 `revision_layout_already_applied`。
- タスクの状態は自動で変えない (反映しても `resolved` にはしない。アプリ側の修正が残っていることがある)。
- C++ 版 (§8) はシーンの書き込みも自分で行うので、この 4 つを 1 つのトランザクションにでき、409 `revision_layout_apply_unavailable` を返さない。

## 7. ブラウザ用ライブラリ (`libraries/browser-live-review/`)

設計 §8.5 を写す。組み込み方と host の実装の仕方はライブラリの README。

```js
import { mountPraeformaLiveReview } from './praeforma-live-review/index.mjs';
const review = mountPraeformaLiveReview({
  baseUrl: pfUrl, projectId, layoutId,
  app: { name: 'MyGame', build: '1.0.0' },
  headers: () => ({ Authorization: `Bearer ${token}` }),
  host: { pause, resume, isPaused, jumpTargets, jump, capture, boundariesAt, scene, viewport, setInputCapture, layout },   // どれも任意
  submitUrl,                                                       // 任意。登録の POST をここへ送る (中継を通す構成)
});
review.setScene(nextLayoutId);  review.destroy();
```

- `host.boundariesAt(x, y)` があれば、DOM の要素の代わりにその結果を境界に使う (画面を canvas 1 枚に自分で描くアプリ向け。`target.kind` は `ui` / `actor` / `object`)。
  `host.scene()` は現在のシーン (§1 の `scene`) を返す。`host.viewport()` があれば、ビューポートをそこから取る (無ければ対象の要素の矩形、それも無ければ窓)。
- `host.setInputCapture(mode)` (`none` / `pointer` / `all`): window でキーやポインタを受けるアプリ、ゲームパッドを読むアプリは実装する。
  赤入れモードのあいだはずっと `all` (ゲームへの入力を全部止める。停止しているかどうかに依らない)。注釈の入力欄が focus を持つあいだも `all`。通常時はポインタがツールバーの上にあるあいだだけ `pointer`、それ以外は `none`。
  ホストは `all` のあいだ自分の入力の処理をせず、`preventDefault` もしない。`host.setInputCapture` が無いときは、赤入れの欄に「このアプリは機器の入力を止められません」と出す。
  ライブラリ自身も、自分の UI の中で起きたキーとポインタのイベントを Shadow DOM の外へ伝えず、赤入れのあいだは全面の層でポインタを受けて focus を自分の UI に移す。
- `host.layout = { editable(target), apply(target, rect), revert(target) }` があれば配置ツールが使える (設計 §17)。`apply` はアプリ自身の座標系での矩形 (`{ unit, rect }`) を返し、断るときは `null` を返す (UI は直前の位置に戻し、その操作から指摘を作らない)。
  無ければ `createDomLayoutHost()` を使える: 移動は `transform` に `translate()` を**後ろにつなげ** (元からある変形を消さない)、大きさは inline の `width` / `height` で反映し、元の inline の値を控えて `revert` で戻す。
  `data-pf-id` 属性があれば `attrs.pfId` に入れる (Pf のシーンの部品と結び付ける任意の規約)。レイアウトが周りに波及する要素 (flex / grid の子) では見た目が実際の修正後と一致しないことがある。
- `createErgoWasmHost(Module, { canvas })`: Ergo の C の橋 (設計 §5.4) を呼ぶ host アダプタ。撮影は橋から受けた RGBA8 を canvas に移して返す。
  橋は Ergo の `include/ergo/live_review/c_bridge.h` (`ergo_lr_*`) で、関数名の対応は `ergo-bridge.mjs` の `ERGO_BRIDGE` の表 1 か所。橋の関数が Module に無い機能は出さない。
  JSON の関数は NUL を除いた長さを返し、入らなければ長さ + 1 で取り直す (C-42)。撮影の問い合わせ `ergo_lr_capture_poll` は 1 = 撮れた・0 = 待ち・-1 = 失敗 (C-43)。
  配置は部品の id で `ergo_lr_layout_editable` / `ergo_lr_layout_apply` を呼び、橋の `{unit,x,y,w,h}` を `{ unit, rect }` にする (C-44)。
  Ergo の境界の JSON には動かす前のアプリ自身の座標が無いので、Ergo のアプリの配置の指摘には `host` の `from` が付かない。
- `submitUrl` を渡すと `baseUrl` / `projectId` / `headers` は使わない (プロジェクトと認証は中継する側が決める)。
  ライブラリが応答から読むのは `{ task: { id, title }, replayed, warnings }` と状態コードだけ (中継はこれだけを返せばよい。Pf に直接送るときも同じ項目だけを読む)。
  このとき Pf への到達可否は事前に確かめず、直近の送信の結果で表示する (`baseUrl` のときは `/api/health` で確かめる)。
- 依存なしの ESM (ビルドなしで読める `.mjs` と型定義 `.d.mts`)。UI は閉じた Shadow DOM の中に作り、アプリの CSS と混ざらないようにする。選択の対象から自分の要素を除く。
- 選択は `document.elementsFromPoint` で内側の要素から。親へ広げる操作はホイールか同じ場所の再クリック。
- `host.pause` が無いときは、付属の `createDomTimeHost()` を使える: `document.getAnimations()` の一時停止と、`<video>` / `<audio>` の一時停止。`requestAnimationFrame` やタイマーで動く処理は止められない。
- ライブラリは自分が取った停止の要求 (停止ボタン・修正で自動停止) だけを離す。他の理由で止まっているときは「停止中 (他の要求)」と表示する。
- `host.capture` (`Blob` か `HTMLCanvasElement` を返す) があればそれに指摘を焼き込む。無ければ画像なしで提出する。2 秒で届かなければそのショットは画像なし。DOM を画像にする外部ライブラリは入れない。
- 画像: ショットごとに指摘 (枠・線・番号、配置は前を破線・後を実線・間に矢印) を焼き込み、長辺 1280 px 以下の JPEG (品質 80)。1 MiB を超えたら長辺を半分にして 1 回だけやり直し、それでも超えたら画像なし。1 提出の画像は合計 4 MiB まで (後ろのショットから画像なし)。
- ショット: 停止中に付けた選択・赤ペンは、その停止のあいだ 1 つのショットを共有する (配置を反映した後に付けたものは新しいショット)。動かしたまま付けた指摘は 1 件ずつショットを作る。配置の指摘は停止のあいだ 1 つの「配置のショット」を共有し、配置を確定するたびにその画像だけを撮り直す。ショットは 8 まで。
- 座標は 0..10000 の整数。線は Ramer–Douglas–Peucker (取得時の 1.5 px) で簡約し、1 本 512 点まで。1 指摘 32 本・1 提出 256 本・16384 点まで。
- 未送信の提出は IndexedDB に置き (`localStorage` はおよそ 5 MiB で、画像付きの本文が入らないことがある)、設計 EG-LR-3 と同じ決まりで送り直す:
  UUID と本文を固定して保管してから送り、送り直すときは保管したバイト列をそのまま送る (PF-LR-1)。

| 結果 | 未送信の保管 |
|---|---|
| 2xx (201 / 200 replayed) | 消す |
| 400 / 404 / 409 / 413 (とそれ以外の 4xx、リダイレクト) | 送り直さない。「失敗」として残し、理由と破棄ボタンを出す |
| 401 / 403 | 送り直さない。「設定待ち」として残す (再送ボタンで送り直す) |
| 429・5xx・時間切れ (10 秒)・切断 | 間隔を倍々にあけて送り直す (最初 5 秒、上限 1 時間)。読み込んだときにも 1 回送る |

  未送信は 20 件または 64 MiB まで。超えるときは提出を受け付けない。保管するのは本文と送信先の URL だけで、トークンは保存しない。
  IndexedDB が使えない環境では保管せず、送信に失敗した提出はページを閉じると失われる、と提出の前に表示する。
- 送信先の決まり: `http:` は loopback に限り、それ以外は `https:`。URL に資格情報・クエリ・フラグメントを許さない。リダイレクトは追わない。応答は 64 KiB まで読む。
- 上限の定数 (§1) は `limits.mjs` に置き、サーバーの検証 (`shared/live-review.ts` の `LIVE_REVIEW_LIMITS`) と同じ値にする。サーバー側のテストで一致を確かめる。
- 別 origin から使うときは、同じ origin の proxy を通す (§2 の Origin の決まり)。Pf の許可 origin に入れられるのは https の完全一致だけ。
- 「破棄」は 2 回押して確定する (未提出の指摘を消すのは確認を通ったときだけ)。破棄は試し置きも全部外す。提出が成功しても試し置きは残し、ツールバーに「試し置き N 件」と「全部元に戻す」を出す。`destroy()` は試し置きを外し、ライブラリが取った停止の要求を離す。

## 8. C++ 版 (`native/`、設計 §8.7)

- ルートは `native/src/pf/routes/revision_tasks.cpp` (7 本。`server/src/lib/native-forward.ts` の `NATIVE_ROUTES` で Node から転送する)。
  提出は `revision_task_submit.cpp`、「シーンに反映」と結び付きは `revision_task_apply.cpp`、表の読み書きは `revision_task_store.cpp`。
- 検査 (`pf-live-review/1`・上限・配置の決まり)、題名と断片の本文、状態の表、結び付きと位置の計算は `native/src/pf/live_review/` (Node の `shared/live-review.ts` と `server/src/lib/revision-*.ts` の写し)。
  同じ入力で同じ結果になることを、Node 版で作った期待値 (`native/tools/gen-live-review-fixtures.mjs` → `native/tests/fixtures/live-review.json`) と ctest (`praeforma_native_live_review`) で確かめる。
  Node 側を変えたら期待値を作り直す: `cd server && node --import tsx ../native/tools/gen-live-review-fixtures.mjs > ../native/tests/fixtures/live-review.json`。
- 役割 (閲覧は全役割、編集は owner・planner・designer・programmer・reviewer、「シーンに反映」は owner・planner)、project の絞り込み (PF-LR-4)、個人用モードの Origin の検査、
  画像の応答ヘッダ (`x-content-type-options: nosniff`、`content-security-policy: default-src 'none'; sandbox`) は Node 版と同じ。
- PF-LR-1 (再送): 受け取った本文の生のバイト列の SHA-256 で比べる。壊れた UTF-8 と JSON でない本文は 400 `invalid_live_review` `{ code: 'invalid_json' }`。
- PF-LR-2: 断片・タスク・画像は 1 つのトランザクションで登録する。先に同じ提出が登録されていれば、再送 (200) か 409 `revision_task_event_conflict` として答える。
- 「シーンに反映」(PF-LR-6〜8): タスクの行のロック → シーンの行のロック (`FOR UPDATE OF d`) と照合・保存の検査 → シーンの保存 (通常の保存と同じ compare-and-swap、`persist_scene`) → `layout_applied` の記録を 1 つのトランザクションで行う。
  `canApplyLayout` は役割 (owner・planner) だけで決まる。
