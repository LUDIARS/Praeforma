# Praeforma live review (browser)

動いているブラウザのアプリの画面に、再生 / 停止・修正 (赤入れ)・ジャンプのツールバーを重ね、
指摘を Pf の「仕様修正タスク」(`pf-live-review/1`) として登録するライブラリ。
仕様: [spec/feature/live-review.md](../../spec/feature/live-review.md) §5 (設計 §8.5)。

- 依存なしの ES モジュール。ビルドは要らない。このフォルダの `.mjs` 一式 (`ui/`・`tools/` を含む) をアプリの配信物に置き、`index.mjs` を読む。
- UI は閉じた Shadow DOM の中に作るので、アプリの CSS と混ざらない。自分の UI の中のキー・ポインタのイベントは Shadow DOM の外へ伝えない。
- 呼ぶまで何も作らない。`destroy()` で UI を外し、ライブラリが取った停止の要求を離し、試し置きを元に戻す。

## 組み込み方

```js
import { mountPraeformaLiveReview, createDomTimeHost, createDomLayoutHost } from './praeforma-live-review/index.mjs';

const review = mountPraeformaLiveReview({
  baseUrl: pfUrl,            // https、または loopback の http だけ。資格情報・クエリ・フラグメントは不可
  projectId,
  layoutId,                  // 任意。host.scene が無いアプリ向けの現在の Pf シーン
  app: { name: 'MyGame', build: '1.0.0' },   // platform の既定は web、engine の既定は web
  headers: () => ({ Authorization: `Bearer ${token}` }),   // 送るたびに呼ぶ。ライブラリは保存しない
  host: { ...createDomTimeHost(), layout: createDomLayoutHost() },   // どれも任意 (下の表)
});
review.setScene(nextLayoutId);
review.destroy();
```

中継を通す構成 (プロジェクトと認証はアプリのサーバーが決める) では `submitUrl` を渡す。このとき `baseUrl` / `projectId` / `headers` は使わない。

```js
mountPraeformaLiveReview({ submitUrl: '/api/review/revision-tasks', app, host });
```

中継が返すのは `{ task: { id, title }, replayed, warnings }` と状態コードだけでよい。ライブラリが応答から読むのはこれだけ
(Pf に直接送るときも同じ)。中継は受け取ったバイト列を変えずに Pf へ送る (Pf の冪等は生のバイト列で判定する)。

### 別 origin・別ポートのアプリ

Pf の個人用モードは、状態を変える要求に `Origin` を求め、Pf と同じ origin か `PRAEFORMA_ALLOWED_ORIGINS` に完全一致で書いた https だけを許す。
別ポートで動くアプリ (開発サーバーなど) は、そのサーバーに Pf への proxy を置いて同じ origin にする (Vite なら `server.proxy`)。
proxy の URL を `baseUrl` (または `submitUrl`) に渡す。ポート番号はコードに書かず、アプリの設定から渡す。

## host の実装の仕方

`host` の項目はどれも任意。無い機能はボタンを無効にし、理由を表示する。

| 項目 | 役割 | 無いとき |
|---|---|---|
| `pause()` / `resume()` / `isPaused()` | ワールドの停止。`pause()` が `false` を返すと「停止できない」扱い | 停止ボタンは無効 |
| `jumpTargets()` / `jump(id)` | 移動先の一覧と移動。成功して `layoutId` がある先へ移ったら現在のシーンを差し替える | ジャンプは無効 |
| `capture()` | ライブレビューの UI を含まない画面 (`Blob` か canvas)。2 秒で届かなければ画像なし | 画像なしで提出 |
| `boundariesAt(x, y)` | 点の下の境界 (内側 → 外側)。canvas 1 枚に自分で描くアプリ向け。`target.kind` は `ui` / `actor` / `object` | DOM の要素 (`document.elementsFromPoint`) |
| `scene()` | 現在のシーン `{ layoutId, frameId, name }` | `layoutId` (オプション / `setScene`) |
| `viewport()` | アプリの描画領域 (窓の余白を含めない)。CSS px | `target` の要素の矩形、無ければ窓 |
| `setInputCapture(mode)` | 入力の取り合い (下記) | 呼ばない |
| `layout` | 配置の書き換え `{ editable, apply, revert }` (下記) | 配置ツールは無効 |

ライブラリは自分が取った停止の要求 (停止ボタンと「修正で自動停止」) だけを離す。他の理由で止まっているときは「停止中 (他の要求)」と表示し、触らない。

### 入力の取り合い (`setInputCapture`)

window でキーやポインタを (capture の段で) 受けるアプリと、ゲームパッド (Gamepad API) を読むアプリは `setInputCapture(mode)` を実装する。
後から読み込んだライブラリはその処理を止められないため。

- `all`: 赤入れモードのあいだずっと (停止しているかどうかに依らない)。注釈の入力欄が focus を持つあいだも同じ。
  アプリはゲームへの入力を全部止める: キー・マウス・ホイール・タッチ・ペン・ゲームパッド・文字入力。自分の処理をせず、`preventDefault` もしない。
  入るときに押されていたボタンとキーは「離した」として 1 回だけ扱い、出るときに押されたままのものは一度離されるまで無視する (赤入れを閉じた操作をゲームに漏らさない)。
- `pointer`: ポインタがツールバーの上にあるあいだ。アプリはポインタ (とタッチ) の処理だけを止める。
- `none`: それ以外。

ライブラリ自身は、赤入れモードのあいだ全面の層でポインタを受け、focus を自分の UI に移し、自分の UI のキーのイベントを外へ伝えない。
`setInputCapture` を渡さないアプリでは、赤入れの欄に「このアプリは機器の入力を止められません」と出る。

### 停止 (`createDomTimeHost`)

自分の時間の仕組みを持たないページ向けに `createDomTimeHost()` を付ける。止まるのは Web Animations (CSS のアニメーションとトランジションを含む) と、
再生中の `<video>` / `<audio>` だけ。`requestAnimationFrame` やタイマーで動く処理は止められない。全体を止めたいアプリは自分の `pause` / `resume` を渡す。

### 配置の書き換え (`layout`)

`layout = { editable(target), apply(target, rect), revert(target) }` があれば配置ツールが使える。

- `apply` は動かしているあいだポインタが動くたびに呼ばれる。`rect` はクライアントの CSS px。アプリはその場で反映し、アプリ自身の座標系での矩形 `{ unit, rect }` を返す。断るときは `null` (UI は直前の位置に戻し、指摘を作らない)。
- 書き換えはページの中だけ (試し置き)。ファイルや設定に書かない。提出しても試し置きは残り、「全部元に戻す」か `destroy()` で外れる。
- `createDomLayoutHost()` は DOM の要素用: 移動は元の `transform` の**後ろに** `translate()` をつなげ (元の変形を消さない)、大きさは inline の `width` / `height` で変える。
  元の inline の値を控え、`revert` で戻す。元の `transform` に拡大縮小や回転があると、`translate` はその座標系で効く。
  レイアウトが周りに波及する要素 (flex / grid の子など) では、見た目が実際の修正後と一致しないことがある。

### `data-pf-id` の規約

要素に `data-pf-id="<Pf のシーンの部品の ID>"` を付けると、選択の対象の `attrs.pfId` と `id` に入る。Pf のシーンの部品と結び付ける任意の規約で、
Pf の画面の「シーンに反映」は、これで結び付いた部品の配置の指摘を Pf のシーンへ反映できる。付けないときの `id` は `data-testid` → 要素の `id` → CSS のパスの順。

DOM の対象から取るのは `selector`・`tag`・`elementId`・`classes` (8 個まで)・`role`・`text` (80 文字まで)・`pfId`・`testId` だけ。
入力欄の値は取らない。`text` は `input` / `textarea` / `select` / `[contenteditable]` / `[type=password]` とその子孫からは取らない。

### Ergo (Emscripten) のアプリ (`createErgoWasmHost`)

```js
import { mountPraeformaLiveReview, createErgoWasmHost } from './praeforma-live-review/index.mjs';
mountPraeformaLiveReview({ host: createErgoWasmHost(Module, { canvas }), submitUrl, app: { name, engine: 'ergo' } });
```

Ergo の C の橋 (`include/ergo/live_review/c_bridge.h` の `ergo_lr_*`、設計 §5.4) を呼ぶ。関数名の対応は `ergo-bridge.mjs` の `ERGO_BRIDGE` の表 1 か所にまとめてある。
橋の関数が Module に無い機能は出さない (橋の無い Module では、停止・境界・撮影・配置のどれも出ない)。

リンクの設定 (`EXPORTED_FUNCTIONS`):

```
_malloc,_free,
_ergo_lr_pause_acquire,_ergo_lr_pause_release,_ergo_lr_is_paused,
_ergo_lr_jump_targets_json,_ergo_lr_jump,
_ergo_lr_boundaries_json,_ergo_lr_scene_json,_ergo_lr_viewport_json,
_ergo_lr_capture_request,_ergo_lr_capture_poll,_ergo_lr_capture_copy,
_ergo_lr_layout_editable,_ergo_lr_layout_apply,_ergo_lr_layout_revert,
_ergo_lr_set_input_capture
```

`EXPORTED_RUNTIME_METHODS` に `HEAPU8`。`-pthread` の構成でも動くよう、JS 側は `HEAPU8.slice` で写してから読む。
機能ごとに要る関数: 停止 = `pause_acquire`・`pause_release` (状態は `is_paused`)、ジャンプ = `jump_targets_json`・`jump`、境界 = `boundaries_json`、
撮影 = `capture_request`・`capture_poll`・`capture_copy`、配置 = `layout_editable`・`layout_apply`・`layout_revert`、入力の止め方 = `set_input_capture`。
JSON を返す関数・ジャンプ・境界・撮影・配置には `_malloc`・`_free`・`HEAPU8` も要る。

橋の答えの読み方:

- JSON の関数は NUL を除いた長さを返す。長さ + 1 が渡した領域に入らないときは、長さ + 1 の領域で 1 回だけ取り直す。-1 (橋が入っていない) と 0 は答え無し。
- `ergo_lr_capture_poll` は 1 = 撮れた、0 = 待ち (次のフレームで聞き直す)、-1 = 無い・失敗 (撮影は null)。`ergo_lr_capture_copy` の戻り値が画素のバイト数と合わないときも null。
- `ergo_lr_layout_editable` には部品の id を渡す。`ergo_lr_layout_apply` は `{unit,x,y,w,h}` を返し、ライブラリは `{ unit, rect: [x, y, w, h] }` にする。-1 は断られた。
- 橋の `ergo_lr_state_json` (診断) と `ergo_lr_input_capture` (今の入力の止め方) は呼ばない。

## 赤入れ

- 「修正」で赤入れモードに入る (設定「修正で自動停止」が ON なら同時に止める)。赤入れモードのあいだ、アプリへの入力は届かない。
- ツール: 選択 (ポインタの下の一番内側の境界に吸着、ホイールか同じ場所の再クリックで親へ広げる、ドラッグか Shift で自由矩形)・赤ペン (注釈を確定するまでの線は 1 件)・配置・消しゴム。
- 選択 1 回・赤ペン 1 まとまりごとに注釈の入力欄が出る。Enter で確定 (空でもよい)、Shift+Enter で改行、Esc で取り消し。日本語入力の確定の Enter では確定しない。
- 指摘が 1 件以上になると「修正を提出」が出る。「破棄」は 2 回押して確定する。「終了」で出ても未提出の指摘は消えない。
- 座標はビューポートに対する 0..10000 の整数。停止中に付けた指摘はその停止のあいだ 1 つのショットを共有し、動かしたまま付けた指摘は 1 件ずつショットを作る。ショットは 8 まで。
- 画像はショットごとに指摘を焼き込んだ JPEG (長辺 1280 px・品質 80、1 MiB を超えたら長辺を半分にして 1 回だけやり直す)。1 提出の画像は合計 4 MiB まで (後ろのショットから画像なし)。
- 赤入れの画像にはアプリの画面がそのまま写り、Pf に保存される。利用者の個人データが画面に出るアプリでは、開発用のビルドだけで使う。

## 送信と未送信の保管

- 提出は UUID と本文を固定し、IndexedDB に保管してから送る。送り直すときは保管したバイト列をそのまま送る。保管するのは本文と送信先の URL だけで、トークンは保存しない。
- 結果: 2xx は保管から消す。400 / 404 / 409 / 413 (とそれ以外の 4xx) は送り直さず「失敗」として残し、破棄ボタンを出す。401 / 403 は「設定待ち」で残し、再送ボタンで送り直す。
  429・5xx・時間切れ (10 秒)・切断は 5 秒から倍々 (上限 1 時間) で送り直す。読み込んだときにも 1 回送る。リダイレクトは追わない。応答は 64 KiB まで読む。
- 未送信は 20 件・64 MiB まで。超えるときは提出を受け付けない。
- IndexedDB が使えない環境では保管せず、送信に失敗した提出はページを閉じると失われる (提出の前に表示する)。

## 上限

上限の値 (`limits.mjs` の `LIMITS`) は Pf のサーバーの検証 (`shared/live-review.ts` の `LIVE_REVIEW_LIMITS`) と同じ。サーバー側のテストで一致を確かめている。
