---
title: ライブレビュー — アプリ内の再生 / 停止 / 赤入れから仕様修正タスクを登録する
type: plan
status: proposed
updated: 2026-12-22
---

# ライブレビュー (PF-LIVE-REVIEW) 設計

依頼 (2026-12-22, neco): 動いているアプリの画面に張り付くオーバーレイから、再生・停止・修正 (赤入れ)・ジャンプを行い、
赤入れを Pf の「仕様修正タスク」として登録する。Actio または API で取得して処理できるようにする。
停止はワールドの時間倍率として実装し、Ergo と Pictor の基本実装にする。

追加の依頼 (2026-12-22, neco): Majyuyo の配信ビルドに Pf の SDK (ライブレビュー) を入れて動かせるようにする。
ブラウザ (WebUI) でもデスクトップ (Tela) でも動くこと (§16)。
追加の回答 (2026-12-22, neco): 依頼の「画面配置をリアルタイムに更新」も今回の範囲に入れる (§17)。

この文書は 5 リポ (Praeforma / Ergo / Pictor / Actio / Majyuyo) にまたがる設計の正本。各リポの実装 PR は、この文書の該当節を
自リポの仕様書 (§12 の表) に写してから実装する。食い違ったらこの文書を直してから実装を直す。

確認した版: Praeforma `origin/main 36509ca` (C++ 移行中。ローカル main `c42dc6c` は 41 コミット遅れ)、
Ergo `origin/main 69d2edc`、Pictor `a49c951`、Actio `1cb8654`、Tela `376a1ae`、Majyuyo `3cbfe59` (origin/main と同じ)。
2026-12-22 の時点で main に入ったもの: ① Pictor `21b82ae`、③a Praeforma `d5630f6`、④ Actio `c9634be`。設計レビューは 2 回受けた (2 回目は §16・§17 が対象で、その指摘を反映済み)。

## 0. 決めたこと (要約)

| # | 決めたこと | 理由 |
|---|---|---|
| D1 | 機能名は「ライブレビュー」。登録されるものは「仕様修正タスク」(`spec_revision_tasks`) | Pf の方針 (2026-12-15「画面への指示と仕様の整理に絞る」) の中心に置く新機能。既存の `object_feedback` は方針で中心から外れたので使わない |
| D2 | 停止は `ergo_world_time` に「停止の要求」を足して実現する。ヒットストップとは別の層にする | 停止中にヒットストップの残り時間が減ると、再開時に演出が飛ぶ。複数の要求元 (停止ボタン・赤入れの自動停止・ゲームのポーズ) が互いを解除しないようにする |
| D3 | Pictor は Ergo に依存できないので、Pictor 自身に `WorldClock` を持たせる。Ergo から使うときは時間を明示して渡し、二重に掛けない | PC-RULE-001 (依存方向は consumer → Pictor) |
| D4 | アプリ内プラグインは Ergo の新モジュール `ergo_live_review`。描画に依存しない core と、Tela で描く overlay を別ターゲットに分ける | Web (Emscripten) のホストは DOM で UI を出すので core だけを使う。ネイティブは Tela のレイヤーを足す |
| D5 | オーバーレイはアプリのプロセス内で、最前面のレイヤーとして描く (別プロセスの窓にしない) | 境界の取得・入力の横取り・フレームの撮影がプロセス内でしかできない。Ergo Studio に同じ方式の `TelaLayer` がある |
| D6 | 赤入れの正本は構造化データ (正規化座標 + 対象の識別子 + 注釈)。スクリーンショットは 1 ショット 1 枚の補助で、無くても登録できる | 依頼「位置情報と構造化データで軽量化して運用する」 |
| D7 | ブラウザ用は Pf の `libraries/browser-live-review/` (依存なしの ESM)。データ契約はネイティブと同じ `pf-live-review/1` | 依頼「DOM またはオブジェクト境界」。既存の `browser-overlay` と同じ配り方 |
| D8 | 仕様修正タスクの登録と同じトランザクションで、仕様の断片 (`spec_fragments`) を 1 件登録する | デファードプランニングの要件 3「Cc/Pf で指示した仕様はすべてフラグメントに登録する」 |
| D9 | Pf のサーバーは Node 版に実装し (SQLite と Postgres の両方)、C++ 版への移植は別 PR で行う | C++ 移行は Node 版を物差しにして突き合わせる手順 (native-migration-handoff §4) で、1 項目 1 PR |
| D10 | Actio は Pf から仕様修正タスクを読み、人が担当・期限を決めてバックログへ登録する。Pf 側の状態の正本は Pf | 既存の Pf 仕様精査 (AT-BACKLOG-PLANNING) と同じ向き・同じ判断の置き場所 |
| D11 | Tela で書く UI の宣言と入力 (`ergo_live_review_ui`) を、画面への出し方から分ける。出し方は 2 つ: `ergo_render` のレイヤー (Vulkan) と、CPU で描いた面をホストが自分の描画で最前面に貼る方式 | Majyuyo のデスクトップ版は Win32 + OpenGL 3.3 で、Pictor (Vulkan) の描画も `ergo_render` も持たない。面を貼る方式なら描画 API を問わず同じ UI が出る |
| D12 | Majyuyo は配る版にライブレビューを入れる。設定が無ければ何も起きない (読み込まない・つながない)。ブラウザ版は `browser-live-review` を canvas に重ね、デスクトップ版は Tela の面を重ねる | 追加の依頼 (2026-12-22)。Majyuyo は「配る版に開発用の道具を入れない」作りなので、入れる代わりに実行時の設定で閉じる |
| D13 | 配置の書き換えは 2 段に分ける。(1) アプリの中でその場に反映する「試し置き」(プロセスの中だけの上書き)。(2) 前後の位置を数値で持つ指摘 (`kind: layout`) として提出する。配置の正本 (Pf のシーン、またはアプリの資源) は提出の時点では書き換えない | 試し置きを正本に直結させると、確かめる前の位置が仕様やアプリの資源に入る。Pf のシーンに結び付いた部品だけ、Pf の画面で人が「シーンに反映」を押して正本を変える (§17.5) |
| D14 | 赤入れモードのあいだ、ゲームへの入力は全部止める (キー・ポインタ・ホイール・タッチ・ゲームパッド・文字・その他の機器)。Ergo の `ergo_input` に「遮断の要求」を足して基本実装にする | neco の指示 (2026-12-22)。イベントを横取りするだけでは、機器の状態を毎フレーム読むゲーム (ゲームパッドなど) に入力が届く |

既存の `review-overlay` (`libraries/browser-overlay`・`libraries/native-overlay`) との関係: あちらは仕様を**見せる**表示 (ネイティブ版は別プロセスの窓)。
ライブレビューは指摘を**集める**プロセス内のレイヤーで、両者は API も表も共有しない。

## 1. 用語

| 用語 | 意味 |
|---|---|
| ワールド時間 | ゲームのシミュレーションと演出を進める時間。実時間に倍率を掛けたもの |
| 実時間 | ホストの時計の経過。UI・計測・ライブレビュー自身はこちらで動く |
| 停止の要求 | 「ワールド時間を止めてほしい」という 1 件の要求。1 件でも生きていれば停止する |
| 赤入れモード | 修正ボタンで入る状態。選択・赤ペン・消しゴム・配置が使え、ゲームへの入力は全部届かない (D14、§5.5) |
| 指摘 (annotation) | 選択 1 回、または赤ペン 1 まとまりと、その注釈テキスト |
| ショット (shot) | 指摘を付けた瞬間の画面の文脈 (シーン・ビューポート・フレーム番号・ワールド時刻・任意の画像) |
| 境界 (boundary) | 選択ツールが吸い付く矩形。UI 部品・アクター・描画オブジェクト・DOM 要素 |
| 仕様修正タスク | 1 回の提出で Pf に登録される 1 件。指摘 1 件以上を持つ |

## 2. 全体構成

```
[アプリ (Ergo ホスト)]                                  [アプリ (ブラウザ)]
  ergo_world_time  ← 停止の要求                           host アダプタ (pause / resume / jump / capture)
  ergo_live_review (core)                                 browser-live-review (ESM)
    ├ overlay (Tela レイヤー)                                  │
    ├ 境界 / ジャンプ / 撮影 の供給口 (ホストが実装)             │
    └ 送信 (outbox → HTTP)                                     │
            │  POST pf-live-review/1                           │
            └──────────────┬───────────────────────────────────┘
                           ▼
                 [Praeforma]  /api/projects/:pid/revision-tasks
                   spec_revision_tasks (+ 画像) / spec_fragments 1 件 / Web の一覧・詳細
                           │ GET (一覧・詳細・画像)、PATCH (状態・外部参照)
              ┌────────────┴────────────┐
              ▼                         ▼
        [Actio] 計画画面で読み、       [API を直接使う処理系 (AI セッションなど)]
        バックログへ登録
```

Pictor の `WorldClock` はこの流れの外にある基本実装で、Ergo を使わないホストでも同じ停止ができるようにするもの (§4)。

## 3. ワールド時間: Ergo (`ergo_world_time`)

### 3.1 モデル

```
実効倍率 = 停止中 ? 0 : 効果倍率
```

- 効果倍率: 今ある HitStop / HitSlow の結果。意味は変えない (単一効果・上書き。HitSlow の経過は今と同じく実時間で数える)。
- 停止: 停止の要求が 1 件以上あるあいだ。
- 持続するスロー再生 (基準倍率) は依頼に無いので今回は足さない。足すときも下の API と両立する。

### 3.2 追加する API (`include/ergo/world_time/world_time.h`)

```cpp
struct FrameTimes { float real_dt; float world_dt; float time_scale; bool paused; };
using PauseToken = std::uint32_t;                  // 0 は無効

PauseToken  acquire_pause(std::string_view reason); // 要求を 1 件足す。reason は診断用 (64 バイトまで)
void        release_pause(PauseToken);              // 冪等。無効・解放済みは何もしない
bool        is_paused() const;
std::size_t pause_count() const;
float       effect_time_scale() const;              // HitStop / HitSlow だけの倍率
FrameTimes  advance(float real_dt);                 // 1 フレーム進める
double      world_time_seconds() const;             // world_dt の累積
```

既存の `update(real_dt)` は `advance(real_dt).world_dt` を返す薄い包みとして残す。`current_time_scale()` は実効倍率を返す。

リンク時に機能を外す無効版 (`src/world_time/world_time_dummy.cpp`) にも同じ関数を足す: `acquire_pause` は 0 を返し、`is_paused` は偽、
`advance` は `world_dt = real_dt`。ライブレビューは 0 の token を「このアプリは停止できない」と表示する。

### 3.3 不変条件

- **EG-WT-1**: 停止中の `advance()` は `world_dt = 0` を返し、HitStop の残り時間と HitSlow の経過時間を進めない。再開したフレームから続きを進める。
- **EG-WT-2**: 停止の要求は要求元ごとに独立。ある要求の解放が他の要求を解放しない。`force_stop()` は効果だけを打ち切り、停止の要求には触れない。
- **EG-WT-3**: 何も要求していなければ、戻り値・フェーズ・observer への通知は今と同じ (既存テストを変えずに通す)。
- **EG-WT-4**: observer への通知は、毎フレームのものも `force_stop()` などがその場で出すものも、実効倍率で行う (停止中は 0)。
  停止中に `force_stop()` を呼んでも 1.0 は通知されない。
- **EG-WT-5**: `world_time_seconds()` は減らない。停止中は増えない。

### 3.4 基本実装としての採用

- `ergo::render::FrameContext` の項目は増やさない。`dt` を「ワールド時間の経過」と文書で定義する (今 `dt` を読むレイヤーは無いので挙動は変わらない)。
  実時間が要るもの (ライブレビュー) は、自分の `tick(real_dt)` で受け取る。ergo_render は ergo_world_time に依存させない。
- `spec/setup/integrate-modules.md` の順序表 5 を `advance()` に書き換え、「UI・計測・ライブレビューは real、シミュレーションと演出は world」を明記する。
  アニメーション (`ctx.anim`) を自分で進めるホストは `world_dt` を渡す、とも書く。
- `examples/compose_loop` に停止を足し、`--check` で「停止中の N フレームは位置・HP・スコアが変わらず、再開後に続きから進む」ことを確かめる。
- 音は止めない。BGM を止めたいホストは `ITimeScaleTarget` で受けて自分で決める (仕様書に書く)。

## 4. ワールド時間: Pictor (`pictor::WorldClock`)

Pictor は最下層なので Ergo の型を使わない。同じ考え方の小さな時計を Pictor 自身が持つ。

```cpp
// include/pictor/core/world_clock.h
struct FrameTime { float real_delta; float world_delta; float time_scale; bool paused; };
class WorldClock {
public:
    void set_time_scale(float);   // (0, 8] に丸める。非有限と 0 以下は無視 (止めるのは set_paused)
    void set_paused(bool);
    FrameTime advance(float real_delta);   // world = paused ? 0 : real × scale
    double world_time() const;  double real_time() const;
};
```

- `PictorRenderer` と `WebGLRenderer` が `world_clock()` を持つ。
- `begin_frame(float delta_time)` は「実時間の経過」として受け、内部の時計で `FrameTime` を作る。時計が既定 (倍率 1・停止なし) なら今と同じ挙動。
- `begin_frame(const FrameTime&)` を足す。ホストが自分で時間を決めるとき (`ergo_world_time` の結果を持つホストが渡すとき) はこちらを使い、内部の時計は掛けない。
  Ergo の中に `begin_frame` を呼ぶ箇所は今は無い (Ergo は `PictorRenderer` を任意の参照として持つだけ)。呼ぶのはホスト。
- **PC-WC-1**: `world_delta` で進む状態 (`AnimationSystem`・`UpdateScheduler`・フレームタップの `t`) は、停止中に進まない。
  フレーム番号で進む時間的な蓄積 (TAA のジッター・SHaRC の `frame_index` など) は止めない (停止中も収束が進むのは正しい)。
- **PC-WC-2**: 計測は `real_delta` を使う。`WebGLRenderer` の fps (今は `delta_time` から計算) を `real_delta` にし、停止中も 0 にならないようにする。
- **PC-WC-3**: 既定の時計では、`begin_frame(float)` の結果は変更前と同じ。
- `c_api` の `pictor_render_frame` は今は時間を捨てているので、今回は対象外にする。
- ホストが自分で `advance(dt)` を呼ぶ Rive / Lottie / vector アニメーションには手を入れない。`world_delta` を渡すよう文書に書く。
- ブラウザの JS パッケージ (`browser/`) は時間を受け取らないので対象外。

置き場所: 仕様 `spec/feature/world-clock.md`、所属は `engine-core`。

## 5. アプリ内プラグイン: Ergo (`ergo_live_review`)

### 5.1 ターゲットの分け方

| ターゲット | 依存 | 役割 |
|---|---|---|
| `ergo_live_review` (core) | `ergo_world_time`・`ergo_common` (jsonm)・`ergo_io` | 状態・指摘・線の簡約・消しゴムの当たり判定・`pf-live-review/1` の書き出し・未送信の保管・設定・C の橋 |
| `ergo_live_review_ui` | core・Tela (Core と Raster) | ツールバーと赤入れの UI の宣言、入力の受け口 (ポインタ・キー・確定した文字)、画像への指摘の焼き込みと JPEG 化。描画 API を持たない |
| `ergo_live_review_overlay` | ui・`ergo_render`・Tela (Gpu)・Pictor (Vulkan) | `IRenderLayer` として最前面に描く (`ergo_render` を使うホスト向け) |
| `ergo_live_review_surface` | ui・Tela (Pictor = CPU の描画) | UI を CPU で描いた面 (`tela::PixelSurface`、premultiplied BGRA8) と「前回から変わったか」を返す。ホストが自分の描画 (OpenGL など) で最前面に貼る |
| `ergo_live_review_http` | core・`ergo_http` (curl) | 送信の実装 |
| `ergo_live_review_ui_kit` | core・`ergo_ui_kit` | `ergo_ui_kit` の木から境界を出す供給口の実装 |

- **EG-LR-7**: `ergo_world_time` と core は、Vulkan・GLFW・Tela・curl なしで、Emscripten でもビルドできる (Ergo の外のホストが `add_subdirectory` でこの 2 つだけを取れる)。
  例外 (`throw` / `try`) を使わない (例外を切ってビルドするホストがある)。`ERGO_BUILD_LIVE_REVIEW` を `cmake/ErgoModuleSets.cmake` の mechanics の一覧に足し、
  `ERGO_MODULE_SET=mechanics` (描画・音・通信を外した構成) でこの 2 つが作れるようにする。Tela をリンクする `_ui` / `_surface` / `_overlay` は、その検査 (`ergo_module_set_verify`) の対象から外す。
- **EG-LR-8**: `ergo_live_review_surface` は UI が変わらないフレームでは描き直さない。ホストは「変わった」と返ったときだけ面を受け取り直す。
  Tela の CPU 描画 (`PictorSurface::render`) は毎回、面全体を描き直すので、「変わったか」は `ReviewUi` が状態を変えるたびに進める版の番号で `_surface` が判断する (入力欄のカーソルの点滅も版を進める)。
  いま引いている線は面に入れない。`ReviewUi::live_stroke()` (折れ線・色・太さ) としてホストに渡し、ホストが自分の描画で線を引く。面を描き直すのは線を確定したときだけ。
  `PictorSurface` が投げる例外 (読めないフォントなど) は `_surface` の中で受け、UI を出さずに理由を 1 行記録する。
- オプション `ERGO_BUILD_LIVE_REVIEW`、既定 OFF (開発用。`ergo_scenario` と同じ扱い)。所属ドメインは observability。

Tela の配線 (今は Ergo Studio だけが持っている):

- Tela の CPU 描画 (`Tela::Pictor`) と GPU 描画 (`Tela::Gpu`) を組む手順は、今 `cmake/ErgoStudioTela.cmake` にあり `ERGO_BUILD_STUDIO` の中からしか呼ばれない。
  これを共通の `cmake/ErgoTela.cmake` に出し、Studio と `ERGO_BUILD_LIVE_REVIEW` の両方から呼ぶ (`ERGO_TELA_SOURCE_DIR` で Tela の checkout を指す。Pictor をファイルとして渡す手順も同じ場所)。
- パッケージの仕組みの Tela (`cmake/packages/tela.cmake`、Core だけ) しか無い構成では、`_overlay` と `_surface` を作らず、作らなかった理由を configure の出力に 1 行出す。core・`_ui`・`_http` は作る。
- Tela は C++20、Ergo は C++17。`_ui` / `_overlay` / `_surface` の公開ヘッダには Tela のヘッダを出さない (pimpl)。ホストの翻訳単位は C++17 のままでよい。
  `_surface` が返す面は Ergo 側の値型 (`SurfaceImage { int width, height; const std::uint8_t* bgra_premultiplied; }`) にする。
- `_overlay` が使う `ui_widget.{vert,frag}.spv` は、今 Studio の CMake が glslc で作っている。同じ custom command を `_overlay` ターゲットに付け、置き場所を `Config::shader_dir` で渡す。
- Tela の描画に使う TrueType フォントは同梱しない。ホストが `Config::font_path` で渡す。読めなければ UI を出さず、理由を 1 行だけ記録する (落とさない)。
- `TelaLayer` (`ergo::studio::tela_shell`) を付随モジュール `ergo_tela_layer` へ移し、名前空間を `ergo::tela_layer` に改める (Studio の名前空間を Studio の外から使わないため)。
  Studio 側には別名を残す。Studio 向けの `reveal_` (GpuReveal) は付けたまま移し、ライブレビューは使わない。`GlfwTelaInput` は窓の callback を独占する作りなので Studio に残す。
- 画像の JPEG 化のために `stb_image_write` を `third_party/stb/` に置く (公有 / MIT。版と sha256 を固定し `THIRD_PARTY_NOTICES.md` に追記)。使うのは `_ui` だけ。
  今ある `ergo::custos::detail::encode_png_rgba8` は無圧縮で、1280×720 が 3.5 MiB になり画像の上限に入らない。
  指摘の焼き込みは Tela の CPU ラスタ (`tela/drawing_raster.hpp`) を使う。core は Tela に依存させない。

### 5.2 ホストが渡すもの (供給口)

```cpp
struct Boundary { std::string kind, id, path, label; RectPx rect; std::optional<Vec3> world_position; std::string attrs_json; };
class IBoundaryProvider { public: virtual std::vector<Boundary> hit(PointPx) const = 0; };   // 内側 → 外側の順
struct JumpTarget { std::string id, label, layout_id; };
class IJumpProvider   { public: virtual std::vector<JumpTarget> targets() const = 0; virtual bool jump(std::string_view id) = 0; };
class IFrameCapture   { public: virtual void request(std::function<void(std::optional<Image>)> done) = 0; };  // オーバーレイを含まないフレーム (RGBA8)
class IShotEncoder    { public: virtual std::optional<Bytes> encode(const Image&, const ShotMarks&) = 0; };  // 焼き込み + JPEG。`_ui` が実装
class ITransport      { public: virtual Response post(const Request&) = 0; };                 // 作業スレッドから呼ばれる
class IInputGate      { public: virtual void set_blocked(bool) = 0; };                        // 真 = ゲームへの入力を全部止める (§5.5)
class ILayoutEditor   { public: virtual bool editable(const Boundary&) const = 0;                   // 動かせる対象か
                                virtual std::optional<HostRect> apply(std::string_view target_id, RectPx) = 0;  // その場で反映し、アプリ自身の座標系での矩形を返す。空 = 断った
                                virtual void revert(std::string_view target_id) = 0; };            // その対象の上書きを外す (§17)
```

- どれも任意。無い機能はボタンを無効にして理由を表示する (ジャンプ先なし・撮影なし = 画像なしで提出・境界なし = 自由矩形だけ)。
- 撮影は非同期。画面の読み出しは描画スレッドでしかできないホストがある (`ergo::render::ScreenshotBridge` は要求と完了をスレッド間で受け渡している)。
  `done` はどのスレッドから呼んでもよく、`Session` は次の `tick()` で受け取る。ホストはオーバーレイを描く前の画面を読む
  (`FrameComposer` ならオーバーレイのパスの前のパス間 hook。自分で描くホストは UI の面を貼る前)。
  受け取った画像は長辺 1280 px に縮めて持つ。2 秒待って届かなければ、そのショットは画像なしにする。提出の時点で撮影待ちがあれば、ボタンは「撮影中」になる。
- 境界の供給口は複数登録でき、登録順に結果をつなぐ (UI → ワールドの順を想定)。`kind` は `ui` / `actor` / `object`。`attrs_json` は 2 KiB まで。
- 設定 `Config`: Pf の URL・プロジェクト ID・任意のトークン・アプリ名とビルド・保存先ディレクトリ・有効 / 無効。
  URL とポートはコードに埋め込まない。ホストが Pf のカタログ由来の値 (`PRAEFORMA_URL`) を渡す。トークンは保存もログ出力もしない。
- 現在のシーンはホストが `set_scene({layout_id, frame_id, name})` で知らせる。

入力の受け口 (`_ui` の `ReviewUi`。`Session` を持ち、Tela の runtime を内側に隠す):

```cpp
struct Viewport     { int width, height; float dpi_scale; };          // アプリの描画領域。論理 px
struct PointerEvent { PointerPhase phase; PointerButton button; float x, y; float wheel_y; std::uint32_t modifiers; };
struct KeyEvent     { Key key; bool pressed; std::uint32_t modifiers; };
void set_viewport(const Viewport&);
bool on_pointer(const PointerEvent&);   // 真 = ライブレビューが使った。ホストはアプリへ流さない
bool on_key(const KeyEvent&);
bool on_text(std::string_view utf8);    // 確定した文字 (IME の確定文字列を含む)
void tick(float real_dt);               // 実時間。送信結果・撮影の受け取りもここ
```

- ホストは入力を先にライブレビューへ渡し、偽が返ったものだけをアプリへ流す。座標はビューポート左上を原点とする論理 px。
- 赤入れモード中はすべて真を返す (EG-LR-4)。通常時は、ツールバーの上 (Tela の排他領域) に当たったポインタだけ真。キーと文字は偽。
  これで止まるのはイベントとして届く入力だけ。機器の状態を読む入力 (ゲームパッド・押されているキーの問い合わせ) は `IInputGate` で止める (§5.5)。
- 赤ペンと消しゴムのドラッグは Tela の部品操作ではないので、`ReviewUi` が `Session` の線の API へ直接渡す。
- GLFW のホスト向けに、`_overlay` に `attach_glfw(GLFWwindow*)` を置く: 既にある callback を控えてから自分のものを入れ、使わなかった入力は元の callback を呼ぶ。

### 5.3 状態 (`Session`、メインスレッド専用)

```
再生 ⇄ 停止            (停止ボタンの要求 user_pause)
通常 ⇄ 赤入れモード     (設定が ON なら入るときに redline_pause を取り、出るときに離す)
```

- **EG-LR-1**: ライブレビューは自分が取った停止の要求だけを離す。停止ボタンで止めてから赤入れに入って出ても、止まったまま。
- **EG-LR-2**: 「修正を提出」は指摘が 1 件以上のときだけ出る。0 件では提出の操作そのものが存在しない。
- **EG-LR-3**: 提出は UUID と本文を固定してから保存先 (`<storage_dir>/outbox/<uuid>.json`) に書き、その後で送る。
  送り直すときは同じ UUID と同じバイト列を送る。結果ごとの扱いは下の表。

| 結果 | 未送信の保管 (outbox) |
|---|---|
| 201 / 200 (replayed) | 消す |
| 400 / 404 / 409 / 413 | 送り直さない。「失敗」として残し、理由と破棄ボタンを出す |
| 401 / 403 | 送り直さない。「設定待ち」として残す (設定が変わったら手動で再送) |
| 429・5xx・時間切れ・切断 | 間隔を倍々にあけて送り直す (最初 5 秒、上限 1 時間)。起動時にも 1 回送る |

  outbox は 20 件または 64 MiB まで。超えるときは提出の前に知らせ、新しい提出を受け付けない。
- **EG-LR-4**: 赤入れモード中、ゲームへの入力は全部届かない (キー・ポインタ・ホイール・タッチ・ゲームパッド・文字・その他の機器。§5.5)。停止しているかどうかに依らない。通常時はツールバーの上のポインタだけを取る。
- **EG-LR-5**: 送信は作業スレッドで行い、フレームを止めない。結果は次の `tick()` で受け取る。
- **EG-LR-6**: 未提出の指摘を残したまま赤入れモードを出ても消さない。捨てるのは「破棄」の確認を通ったときだけ。
- ジャンプは停止中でも実行でき、停止の状態を変えない。成功し `layout_id` があれば現在のシーンを差し替える。

### 5.4 Web (Emscripten) のホスト向けの C の橋

`include/ergo/live_review/c_bridge.h` に `extern "C"` で最小の口を出す: 停止の要求と解放・停止中か・ジャンプ先の一覧 (JSON)・ジャンプ・点の境界 (JSON)・
現在のシーン (JSON)・撮影 (RGBA8 のバッファと大きさ。次のフレームの描画後に取れる)・配置 (動かせるか / 反映 / 元に戻す。§17)。
ブラウザ側のライブラリ (§8.5) の host アダプタ (`createErgoWasmHost`) がこれを呼ぶ。UI と送信はブラウザ側が持つ。
JSON は呼び出し側が渡したバッファに書き、入り切らなければ必要な長さを返す (橋の中で確保した領域を JS に解放させない)。

- 入力の取り合い: `set_input_capture(mode)` (`none` / `pointer` / `all`) を出す。ブラウザのアプリが window でキーやポインタを先に取っていると、後から読み込んだライブラリでは止められない。
  ライブラリは、赤入れモードのあいだずっと `all` を渡し、出たら `none` に戻す。通常時は、ポインタがツールバーの上にあるあいだだけ `pointer`。
  `all` はゲームへの入力を全部止める (§5.5 の決まりと同じ。橋は `IInputGate` と同じ遮断をホストに掛ける)。ホストは `all` のあいだ自分の入力の処理をせず、`preventDefault` もしない。
- 座標: 境界と配置の矩形は、橋の中でアプリの座標から CSS px (canvas の左上が原点) に直して返す。`viewport()` (§6.3 の描画領域) も橋から返す。
- Emscripten で要るリンクの設定: `_malloc`・`_free` (`EXPORTED_FUNCTIONS`) と `HEAPU8` (`EXPORTED_RUNTIME_METHODS`)。`-pthread` の構成では wasm のメモリが SharedArrayBuffer なので、
  JS 側は `HEAPU8.slice` で写し取ってから `ImageData` や `TextDecoder` に渡す。`glReadPixels` の結果は下の行が先なので、上下を反転して返す。

### 5.5 赤入れモードのあいだ、ゲームへの入力を全部止める (D14)

追加の指示 (2026-12-22, neco): 赤入れお絵かきモードのときは、ゲーム内の入力を全部止める。

- 止める物: キー・マウス・ホイール・タッチ・ペン・ゲームパッド・文字入力 (IME の確定も)・その他の機器 (USB)。イベントで届く入力も、機器の状態を読む入力も止める。
- 止めない物: 窓の操作 (閉じる・大きさの変更・最小化)、OS とブラウザのショートカット、ライブレビュー自身の UI への入力、機器の接続 / 切断の通知。
- 停止とは別の決まり。自動停止が OFF で赤入れに入ると、ゲームは動いたまま入力だけが止まる。
- 録画の再生や自動操作 (Ingenium) が作る入力は対象外 (そういう実行ではライブレビューを開かない。§16.3)。

仕組みは 2 段:

1. `Session` は赤入れモードに入るとき `IInputGate::set_blocked(true)`、出るとき `set_blocked(false)` を呼ぶ (§5.2)。破棄・提出・ライブレビューを閉じる・`Session` の破棄のどれで出ても必ず外す。
2. Ergo の入力 (`ergo_input` の `InputSystem`) に「遮断の要求」を足し、基本実装にする (停止の要求 §3 と同じ形。要求元が複数あっても互いを外さない)。

```cpp
namespace ergo::input {
class BlockToken { /* move-only。破棄で解放 */ };
class InputSystem {
public:
    [[nodiscard]] BlockToken request_block(std::string_view reason);  // 1 件でも生きていれば遮断
    bool is_blocked() const;
    // 既存の mouse() / keyboard() / gamepad() / usb() はそのまま
};
}
```

- **EG-IN-1 (中立)**: 遮断中、`InputSystem` から読める状態は中立になる。ボタンとキーは押されていない、軸とスティックは 0、マウスの移動量とホイールは 0、
  イベントのバッファと observer には何も届かない。機器の読み取り (`poll`) は続ける (接続の検出と、解除後の状態のため)。
- **EG-IN-2 (入るとき)**: 遮断に入ったフレームで、押されていたボタンとキーは「離した」として 1 回だけ届く (押しっぱなしの移動や連射がゲームに残らない)。振動は止める。
- **EG-IN-3 (出るとき)**: 遮断が外れた時点で押されているボタンとキーは、一度離されるまで「押されていない」のまま (赤入れを閉じたクリックやキーがゲームに漏れない)。「押した」のイベントも作らない。
- **EG-IN-4 (独立)**: 遮断の要求は何件でも取れ、自分の分を離しても他の要求が残っていれば遮断は続く。何も要求しなければ、今までと同じ結果になる。
- **EG-IN-5 (無効版)**: 無効版 (`*_dummy.cpp`) にも同じ関数を置く (`request_block` は何もしない token、`is_blocked` は偽)。
- スレッド: 読み取りを別スレッドで行う構成 (`ThreadMode`) でも、遮断の切り替えが効くのはフレームの境 (`beginFrame`)。フレームの途中で状態が変わらない。
- `ergo_live_review_input` (小さな別ターゲット): `InputSystem` に対する `IInputGate` の実装。core は `ergo_input` に依存しない (EG-LR-7)。
- `ergo_input` を使わないホストは `IInputGate` を自分で実装する (Majyuyo は §16.3)。`IInputGate` を渡さないホストでは、止まるのは `ReviewUi` に渡したイベントだけになる。
  その場合はツールバーに「このアプリは機器の入力を止められません」と 1 行出す (止まっていると思い込ませない)。
- テストの観点 (書く): 遮断中の各機器の状態が中立、入るときの「離した」が 1 回、出るときに押されたままのボタンが漏れない、要求の独立、何も要求しないとき既存のテストが変わらず通る、無効版、
  `Session` がどの出方でも遮断を外す、`IInputGate` が無いときの表示。
- ブラウザのアプリ: ライブラリ (§8.5) は赤入れのあいだ全面の層でポインタを受け、focus を自分の UI に移し、キーのイベントを外へ伝えない。
  アプリが window の capture の段で受けるキー・Gamepad API の読み取りは、ライブラリからは止められないので `host.setInputCapture('all')` でアプリが止める (README に書く)。

## 6. 操作の仕様 (ネイティブとブラウザで同じ)

### 6.1 ツールバー

アプリの窓の縁に張り付く小さなパネル (既定は右上。ドラッグで四隅と各辺の中央へ吸着、折りたたみ可)。位置は設定に保存する。

| 部品 | 動き |
|---|---|
| 再生 / 停止 | いまの状態を示す切り替え。停止 = `user_pause` を取る、再生 = 離す。他の要求で止まっているときは「停止中 (他の要求)」と表示する |
| 修正 | 赤入れモードへ。設定「修正で自動停止」(既定 ON) なら同時に止める |
| ジャンプ | ホストが登録した移動先 (画面・シーン・チェックポイント) の一覧を開き、選んだ先へ移る |
| 状態 | 停止中の印、Pf への到達可否、現在のシーン名、未送信の件数 (再送ボタン付き) |
| 設定 | 「修正で自動停止」の切り替え |

### 6.2 赤入れモード

| ツール | 操作 | できる指摘 |
|---|---|---|
| 選択 (クレバー選択) | ポインタの下の一番内側の境界を強調。クリックで確定。ホイール (または同じ場所の再クリック) で親の境界へ広げる。境界が無い所・Shift を押しながらはドラッグで自由矩形 | `kind: select`、`rect` と `target` (自由矩形は `target: null`) |
| 赤ペン | ドラッグで線を引く。注釈を確定するまでに引いた線は 1 つの指摘にまとめる (×印などの複数画を 1 件にする) | `kind: pen`、`strokes` |
| 配置 | 動かせる境界をクリックすると 8 つのつまみが出る。本体のドラッグで移動、つまみで大きさの変更、矢印キーで 1 px (Shift で 10 px)。動かしているあいだ、アプリの画面がその場で変わる (§17) | `kind: layout`、`rect` (前) と `toRect` (後) と `target` |
| 消しゴム | なぞった線を 1 本ずつ消す。選択の指摘は枠に触れたら 1 件消す。線が 0 本になった指摘は消える。配置の指摘に触れたら、その部品を元の位置に戻して 1 件消す | — |

- 選択 1 回、赤ペン 1 まとまりごとに、その近くへ注釈の入力欄を出す。Enter (または確定ボタン) で確定、空のままでも確定できる。日本語入力 (IME の確定文字) を受ける。
  ネイティブでは Tela が確定した文字だけを受けるので、変換中の文字は OS の IME の窓に出る (入力欄の中には出ない)。
- ショットが上限 (8) に達したら、新しいショットが要る指摘は受け付けず、提出を促す。
- 確定済みの指摘は一覧に番号付きで並び、注釈の編集と個別の削除ができる。
- 指摘が 1 件以上になると「修正を提出」が出る。押すと §7 の本文を作って送る。成功したら指摘を空にし、登録された ID を表示する。
- 「終了」で赤入れモードを出る (EG-LR-6)。

### 6.3 軽くするための決まり

- 座標はアプリの描画ビューポートに対する正規化値を 0..10000 の整数で持つ。ビューポートの大きさ (px) と倍率はショットに 1 回だけ書く。
  ビューポートは「アプリの設計上の描画領域」で、窓の余白 (レターボックス) を含めない。Majyuyo ではステージ (1280×720 を窓に合わせた矩形)。
- 線は Ramer–Douglas–Peucker で簡約する (しきい値は取得時の 1.5 px)。1 本 512 点まで、1 指摘 32 本まで、1 提出の線は合計 256 本・合計 16384 点まで。
- Tela の描画は 1 キャンバス 256 コマンド・4096 点まで。ネイティブの UI は、確定した指摘のキャンバス (4096 点ごとに分ける) と、
  いま引いている線のキャンバスを分け、引いているあいだは後者だけを宣言し直す。
- 画像は 1 ショット 1 枚。フレームに、そのショットの指摘 (枠・線・番号) を焼き込み、長辺 1280 px 以下の JPEG (品質 80) にする。
  1 MiB を超えたら長辺を半分にして 1 回だけやり直し、それでも超えたら画像なしにする (登録は続ける)。
  1 提出の画像は合計 4 MiB まで。超えるぶんは後ろのショットから画像なしにする。
- ショットの作り方: 停止中に付けた指摘は、その停止のあいだ 1 つのショットを共有する。動かしたまま付けた指摘は、確定の時点で 1 件ずつショットを作る。
  配置の指摘 (§17) は、選択・赤ペンとは別の「配置のショット」を停止のあいだ 1 つ共有し、配置を確定するたびにそのショットだけを撮り直す
  (動かした後の画面に、動かす前の位置の選択の枠が重ならないように)。上限の 8 には配置のショットも数える。

## 7. データ契約 `pf-live-review/1`

```json
{
  "schema": "pf-live-review/1",
  "clientSubmissionId": "0b6f…(UUID v4)",
  "createdAt": "2026-12-22T05:00:00.000Z",
  "app": { "name": "AdventureCube", "build": "1.4.0+abc123", "platform": "windows", "engine": "ergo" },
  "shots": [{
    "id": "s1",
    "scene": { "layoutId": "01J…", "frameId": "f1", "name": "ホーム" },
    "viewport": { "width": 1920, "height": 1080, "scale": 1 },
    "frame": 12345, "worldTime": 12.34, "paused": true,
    "image": { "contentType": "image/jpeg", "dataBase64": "…" }
  }],
  "annotations": [
    { "id": "a1", "shotId": "s1", "kind": "select", "note": "HP バーをもう少し左へ",
      "rect": [120, 80, 2400, 300],
      "target": { "kind": "ui", "id": "hud/hp_bar", "path": "hud/hp_bar", "label": "HP Bar", "attrs": {} } },
    { "id": "a2", "shotId": "s1", "kind": "pen", "note": "ここの余白を詰める",
      "strokes": [[100, 200, 180, 260, 300, 240]] }
  ]
}
```

| 項目 | 決まり |
|---|---|
| 件数 | `shots` 1〜8、`annotations` 1〜64。`shots[].id` と `annotations[].id` はそれぞれ提出の中で一意。すべての `shotId` は `shots` に存在する |
| `scene` | 3 項目とも任意。`layoutId` がプロジェクトに無い (別プロジェクトの物を含む) ときは拒否せず、`layout_id = NULL` で登録して応答に `warnings: ["unknown_layout"]` を付ける。`payload` には送られた値を残す |
| `engine` | `ergo` / `web` / `unity` / `other` (組み込んだプラグインの種類)。`platform` は 32 文字までの自由な小文字 |
| `rect` | `[x, y, w, h]`、0..10000 の整数、`w > 0`・`h > 0`、`x + w ≤ 10000`・`y + h ≤ 10000`。`select` に必須 |
| `target` | `kind` は `ui` / `actor` / `object` / `dom`。`id`・`path`・`label` は各 512 文字まで。`attrs` は JSON で 2 KiB まで |
| `strokes` | 各線は `[x0, y0, x1, y1, …]` の 0..10000 の整数で、長さは偶数の 4〜1024 (2〜512 点)。`pen` に必須で 1〜32 本。1 提出の合計は 256 本・16384 点まで |
| `layout` | `kind: layout` は `target` (null 不可)・`rect` (動かす前)・`toRect` (動かした後。決まりは `rect` と同じ) が必須で、`rect` と `toRect` は違うこと。`rect` は、その部品を最初に動かす直前の境界の矩形 (アプリが決めていた位置)。1 提出の中で同じ `target.id` の `layout` は 1 件まで。任意で `host: { unit, from, to }` (アプリ自身の座標系での前後。`unit` は 32 文字まで、`from` / `to` は有限の数 4 つ) |
| `note` | 0〜2000 文字。制御文字 (改行以外) は拒否 |
| `image` | 任意。`image/jpeg` / `image/png` / `image/webp`、デコード後 1 枚 1 MiB・1 提出の合計 4 MiB まで、先頭バイトが種類と一致すること |
| 本文全体 | 8 MiB まで (ルートの `bodyLimit` に明示する) |

DOM の `target.attrs` (ブラウザ): `selector` (安定した CSS パス)・`tag`・`elementId`・`classes` (8 個まで)・`role`・`text` (80 文字まで)・`pfId` (`data-pf-id` があれば)・`testId` (`data-testid` があれば)。
入力欄の値 (`value`) は取らない。`text` は `input` / `textarea` / `select` / `[contenteditable]` / `[type=password]` とその子孫からは取らない。

## 8. Praeforma

### 8.1 表 (migration `NNN_spec_revision_tasks.sql`、SQLite にも同じ DDL)

作業ツリーは origin/main から作る (ローカル main は遅れている)。migration の番号は、着手した時点の origin/main の最大 + 1 (2026-12-22 時点の最大は 030)。
作る順は CLAUDE.md の決まりどおり: `spec/schema/spec-revision-tasks.md` (正本) → Drizzle の `server/src/db/schema/spec-revision-task.ts`
(C++ 版の表の定義はここから生成される) → migration → SQLite の DDL `server/src/db/spec-revision-task-sqlite.ts` (`spec-sprint-sqlite.ts` と同じ形で、起動時に適用する)。

断片スプリント (027) と同じく、時刻は ISO 8601 の文字列、JSON は文字列で持ち、SQLite と Postgres で同じ文を使う (`runDualTransaction`)。

```sql
CREATE TABLE IF NOT EXISTS spec_revision_tasks (
  id text PRIMARY KEY,                      -- ULID
  project_id text NOT NULL REFERENCES projects(id),
  source text NOT NULL,                     -- 'live-review'
  source_event_id text NOT NULL,            -- clientSubmissionId
  title text NOT NULL,
  status text NOT NULL DEFAULT 'open' CHECK (status IN ('open','in_progress','resolved','rejected')),
  layout_id text REFERENCES layouts(id),    -- 最初のショットのシーン (無ければ NULL)
  app text NOT NULL,                        -- JSON
  payload text NOT NULL,                    -- JSON: 画像のバイト列を除いた shots と annotations
  payload_sha256 text NOT NULL,             -- 受け取った本文の生のバイト列の SHA-256 (正規化しない)
  annotation_count integer NOT NULL,
  assignee text,                            -- 128 文字まで
  resolution_note text NOT NULL DEFAULT '',
  external_ref text,                        -- 256 文字まで。例 'actio:<task-id>'
  fragment_id text REFERENCES spec_fragments(id),
  revision integer NOT NULL DEFAULT 1,
  created_by text NOT NULL, created_at text NOT NULL,
  updated_by text, updated_at text NOT NULL,
  resolved_at text
);
CREATE UNIQUE INDEX IF NOT EXISTS uq_spec_revision_tasks_event ON spec_revision_tasks(project_id, source, source_event_id);
CREATE INDEX IF NOT EXISTS idx_spec_revision_tasks_project ON spec_revision_tasks(project_id, status, created_at);
CREATE TABLE IF NOT EXISTS spec_revision_task_images (
  task_id text NOT NULL REFERENCES spec_revision_tasks(id),
  shot_id text NOT NULL,
  content_type text NOT NULL,
  data_base64 text NOT NULL,                -- 消した画像は空文字
  byte_length integer NOT NULL,             -- デコード後の大きさ (保存量の集計用)
  deleted_at text,
  PRIMARY KEY (task_id, shot_id)
);
```

保存量: 1 プロジェクトの画像 (`byte_length` の合計、消した物を除く) は 500 MiB まで。超える提出は拒否せず、画像を保存しないで登録し、
応答に `warnings: ["images_dropped_storage_full"]` を付ける (指摘を失わないことを優先する)。

### 8.2 API (`/api/projects/:pid/revision-tasks`)

| Method | Path | 権限 | 内容 |
|---|---|---|---|
| POST | `/` | 編集 (owner / planner / designer / programmer / reviewer) | 本文は `pf-live-review/1`。201 `{ task, replayed: false }` |
| GET | `/` | 閲覧 | `status`・`layout_id`・`limit`・`offset`。新しい順。画像と `payload` は含めない。`{ items, hasMore, counts }` |
| GET | `/:tid` | 閲覧 | 1 件と `payload`、画像の URL の一覧 |
| GET | `/:tid/images/:shotId` | 閲覧 | 画像のバイト列。`nosniff` と `content-security-policy: default-src 'none'; sandbox` を付ける |
| PATCH | `/:tid` | 編集 | `{ expectedRevision, status?, assignee?, resolutionNote?, externalRef? }` |
| DELETE | `/:tid/images/:shotId` | 編集 | 画像だけを消す (行は残し、`data_base64` を空にして `deleted_at` を入れる)。写ってはいけない物が写ったときの手段 |

- **PF-LR-1 (冪等)**: 同じ `clientSubmissionId` の再送は、本文の生のバイト列のハッシュが同じなら 200 `{ task, replayed: true }`、違えば 409 `revision_task_event_conflict`。作成者が違う再送も 409。
  クライアントは保管したバイト列をそのまま送る (JSON を組み立て直さない)。
- **PF-LR-2 (一括)**: タスク・画像・断片の登録は 1 つのトランザクション。途中で失敗したら何も残らない。
- **PF-LR-3 (状態)**: `open → in_progress`、`open → rejected` (読んだ時点で却下)、`in_progress → resolved | rejected`、どの状態からも `open` へ戻せる。それ以外の遷移は 409。
  `resolved` / `rejected` にしたとき `resolved_at` を入れ、`open` に戻したら消す。`expectedRevision` が合わなければ 409。
- **PF-LR-4 (所属)**: `:tid` は URL のプロジェクトのものだけを返す。別プロジェクトの ID は 404。
- **PF-LR-5 (表示)**: 注釈・ラベル・`attrs` は画面でテキストとして出し、HTML として入れない。
- 題名はサーバーが作る: `「<最初のショットのシーン名。無ければアプリ名>」への指摘 N 件`。
- 管理イベントは出さない (Cc 連携は 2026-12-15 の方針で中心から外れた。今の要約は「仕様を追加しました。」になり、内容と合わない)。
- 個人用モードの決まりは変えない: 状態を変える要求には `Origin` が必須で、許すのは Pf と同じ origin (loopback の同じポート) と、`PRAEFORMA_ALLOWED_ORIGINS` に完全一致で書いた https だけ。
  - ネイティブのクライアント (Ergo・Majyuyo のデスクトップ版) と Actio は、Unity 版と同じく Pf の URL の origin を `Origin` に付ける。
  - 別ポートで動くブラウザのアプリ (開発サーバーなど) は、そのサーバーに Pf への proxy を置いて同じ origin にする (Vite の `server.proxy` など)。
- 複数人モードでは、トークンの利用者に編集の役割が要る。
- 転送の表 (`NATIVE_ROUTES`) に `revision-tasks` を足さない (C++ 版が入るまで Node が処理する)。`native-forward.test.ts` に「Node に残る」の行を足す。

### 8.3 断片の登録 (D8)

- `source = 'live-review'`、`source_event_id = clientSubmissionId`、作成者は提出者。
- 本文は指摘を文章にしたもの。画像は入れない。

```
[ライブレビュー] ホーム (AdventureCube 1.4.0+abc123)
1. [選択: HP Bar (hud/hp_bar)] HP バーをもう少し左へ
2. [赤ペン] ここの余白を詰める
仕様修正タスク: 01J…
```

- 断片の本文は 20000 文字まで (`spec-fragment-input.ts` の既存の上限。断片の一覧と登録は C++ 版が検証するので、超える行を作らない)。
  各注釈は 300 文字で切り (切ったら末尾に「…」)、それでも超えるなら後ろの指摘から省いて「ほか N 件」と書く。最後の行はタスクの ID なので、全文はタスクで読める。
  組み立ては `shared/live-review.ts` に置く。
- 断片の `created_at` は既存の表の型に合わせる (SQLite は ms の整数、Postgres は timestamptz。`dialectTime` で渡す)。新しい表の ISO 文字列とは型が違う。
- タスクを `resolved` にしても、断片の実装状態は自動で変えない (デファードプランニングの「実装状態は根拠付きで人が更新する」を守る)。

### 8.4 画面 (`web/`)

- プロジェクトのタブに「仕様修正」を足す (未対応 `open` の件数を添える)。
- 一覧: 状態で絞り込み、題名・シーン・指摘数・登録日時・担当・外部参照。
- 詳細: ショットごとに画像と指摘の一覧 (番号・種類・対象・注釈)。画像が無い (または消した) ショットだけ、構造化データから枠と線を SVG で描く
  (画像には指摘が焼き込んであるので、重ねて描かない)。画像を消す操作もここに置く。
  状態の変更、対応メモ、関連する断片と外部参照へのリンク。

### 8.5 ブラウザ用ライブラリ (`libraries/browser-live-review/`)

```js
import { mountPraeformaLiveReview } from './praeforma-live-review/index.mjs';
const review = mountPraeformaLiveReview({
  baseUrl: pfUrl, projectId, layoutId,
  app: { name: 'MyGame', build: '1.0.0' },
  headers: () => ({ Authorization: `Bearer ${token}` }),
  host: { pause, resume, isPaused, jumpTargets, jump, capture, boundariesAt, scene },   // どれも任意
  submitUrl,                                                       // 任意。登録の POST をここへ送る (中継を通す構成)
});
review.setScene(nextLayoutId);  review.destroy();
```

- `host.boundariesAt(x, y)` があれば、DOM の要素の代わりにその結果を境界に使う (画面を canvas 1 枚に自分で描くアプリ向け。`target.kind` は `ui` / `actor` / `object`)。
  `host.scene()` は現在のシーン (§7 の `scene`) を返す。`host.viewport()` があれば、ビューポート (§6.3) をそこから取る (無ければ対象の要素の矩形)。
- `host.setInputCapture(mode)` (`none` / `pointer` / `all`): window でキーやポインタを受けるアプリ、ゲームパッドを読むアプリは実装する (§5.4・§5.5)。README にそう書く。
  赤入れモードのあいだはずっと `all` (ゲームへの入力を全部止める)。`host.setInputCapture` が無いときは、ツールバーに「このアプリは機器の入力を止められません」と出す。
  ライブラリ自身も、自分の UI の中で起きたキーとポインタのイベントを Shadow DOM の外へ伝えない。
- `host.layout = { editable(target), apply(target, rect), revert(target) }` があれば配置ツールが使える (§17)。`apply` はアプリ自身の座標系での矩形 (`{ unit, rect }`) を返し、断るときは `null` を返す。
  無ければ `createDomLayoutHost()` を使える: 移動は `transform` に `translate()` を**後ろにつなげ** (元からある変形を消さない)、大きさは inline の `width` / `height` で反映し、元の inline の値を控えて `revert` で戻す。
  `data-pf-id` 属性があれば `attrs.pfId` に入れる (Pf のシーンの部品と結び付ける任意の規約。README に書く)。
  レイアウトが周りに波及する要素 (flex / grid の子) では見た目が実際の修正後と一致しないことがある、と README に書く。
- `createErgoWasmHost(Module, { canvas })` を付ける。§5.4 の C の橋を呼ぶ host アダプタで、撮影は橋から受けた RGBA8 を canvas に移して返す。
- `submitUrl` を渡すと `baseUrl` / `projectId` / `headers` は使わない (プロジェクトと認証は中継する側が決める)。
  ライブラリが応答から読むのは `{ task: { id, title }, replayed, warnings }` と状態コードだけ (中継はこれだけを返せばよい。Pf に直接送るときも同じ項目だけを読む)。
  このとき Pf への到達可否は事前に確かめず、直近の送信の結果で表示する。

- 依存なしの ESM。UI は閉じた Shadow DOM の中に作り、アプリの CSS と混ざらないようにする。選択の対象から自分の要素を除く。
- 選択は `document.elementsFromPoint` で内側の要素から。親へ広げる操作は §6.2 と同じ。
- `host.pause` が無いときは、付属の `createDomTimeHost()` を使える: `document.getAnimations()` の一時停止と、`<video>` / `<audio>` の一時停止。
  `requestAnimationFrame` やタイマーで動く処理は止められないと README に明記する。
- `host.capture` (`Blob` か `HTMLCanvasElement` を返す) があればそれに指摘を焼き込む。無ければ画像なしで提出する。DOM を画像にする外部ライブラリは入れない。
- 未送信の提出は IndexedDB に置き (`localStorage` はおよそ 5 MiB で、画像付きの本文が入らないことがある)、EG-LR-3 と同じ決まりで送り直す。
  IndexedDB が使えない環境では保管せず、送信に失敗した提出はページを閉じると失われる、と提出の前に表示する。
- 上限の定数 (§7) はサーバーの検証と同じ値にし、サーバー側のテストで一致を確かめる。
- 別 origin から使うときは、同じ origin の proxy を通す (§8.2 の Origin の決まり)。Pf の許可 origin に入れられるのは https の完全一致だけ。

### 8.6 共有コード

`shared/live-review.ts` に、型・上限・zod の検証・題名と断片本文の組み立てを置き、サーバーと `web/` が使う。

### 8.7 C++ 版への移植 (別 PR)

`spec/plan/native-migration.md` の移行の対象 (仕様の群) に `revision-tasks` を足し、Node 版が main に入った後に
native-migration-handoff §4 の手順で移す (`native/src/pf/routes/revision_tasks.*`・生成スキーマ・`NATIVE_ROUTES`・`write-parity.mjs`)。
それまでは Node 版が応える (Postgres の構成でも、転送の表に無いルートは Node が処理する)。
移すのは ③c が main に入った後で、「シーンに反映」(§17.5) のルートも同じ PR で移す (C++ 版ではシーンの書き込みと同じトランザクションにできる)。

## 9. Actio

- `PraeformaClient` に、仕様修正タスクの一覧・1 件・外部参照の書き戻し (PATCH) を足す。接続先は今と同じ `PRAEFORMA_URL` / `PRAEFORMA_TOKEN` だけ。
- ルート (チームの leader 以上、既存の `planning/praeforma` と同じ):

| Method | Path | 内容 |
|---|---|---|
| GET | `/:teamId/planning/praeforma/projects/:pid/revision-tasks` | Pf の一覧 (既定は `open`) と、登録済みの Actio タスク |
| GET | `…/revision-tasks/:tid` | Pf の 1 件。画像は Actio が中継する (`…/images/:shotId`) |
| POST | `…/revision-tasks/:tid/backlog` | `{ assigneeId, deadline, estimatedMinutes, note }` でバックログへ登録 |

- **AT-PFR-1**: `source = 'praeforma-revision'`、`source_ref = <team>:<project>:<task>` を冪等の鍵にする。同じタスクの再登録は既存の ID を返す。
  今の取り込み (`praeforma-review`) は「探してから入れる」だけで、`source_ref` に一意の索引が無い。Postgres では `source_ref` の advisory lock を取ってから探す (同時の 2 件が両方入らないように)。
- **AT-PFR-2**: 登録の直前に Pf を読み直し、`resolved` / `rejected` のタスクは登録を拒む。
- **AT-PFR-3**: 担当・期限・見積は人が入れる。Actio が決めない。`note` は既存の取り込み (`reviewNote`) と同じく必須にする。
- **AT-PFR-4**: 登録に成功したら Pf へ書き戻す。AT-PFR-2 で読んだ `revision` を `expectedRevision` にする。
  Pf 側が `open` なら `externalRef: 'actio:<id>'` と `status: 'in_progress'`、すでに `in_progress` (API を直接使う処理が先に取った) なら `externalRef` だけを書き、担当は変えない。
  書き戻しの失敗 (409 を含む) は登録を取り消さず、結果に「Pf への反映に失敗」と出す。
- **AT-PFR-5**: `PraeformaClient` は、書き込み (PATCH) に `Origin: <PRAEFORMA_URL の origin>` を付ける (Pf の個人用モードの決まり。今のクライアントは GET だけで、付けていない)。
- タスクの本文は、シーン・指摘の一覧 (番号・対象・注釈)・Pf のタスクへの参照。画像は埋め込まず参照する。
  知らない種類 (`kind`) の指摘は落とさず、「[その他]」として種類名と注釈を出す (Pf が先に種類を足しても壊れないように)。
- 計画画面の Pf の欄に「仕様修正」の一覧と登録フォームを足す。
- Actio のタスクが完了しても Pf のタスクは自動で `resolved` にしない (処理した側が Pf の API か画面で閉じる)。

## 10. API を直接使う処理

AI セッションなどが Actio を通さずに処理するときの手順は、`GET /revision-tasks?status=open` → `PATCH` で `in_progress` と `assignee` →
作業 → `PATCH` で `resolved` と `resolutionNote` (対応した PR などの参照)。`expectedRevision` の 409 は、他の処理が先に取ったことを意味する。

## 11. 境界とセキュリティ

- 送信先は設定された Pf の URL だけ。`http:` は loopback に限り、それ以外は `https:`。URL に資格情報・クエリ・フラグメントを許さない。リダイレクトは追わない。時間切れは 10 秒。
- トークンは保存しない。未送信の保管 (outbox) に入れるのは本文だけ。
- アプリ内のモジュールが読む外部入力は Pf の応答だけで、64 KiB を上限にする。C++ の入力の扱いは Lorica と `cpp-conventions` に従う。
- 赤入れの画像にはアプリの画面がそのまま写る。Pf に保存されることをツールバーの提出の説明に 1 行で書く。
- Pf は個人データを持たない決まり (Cernere の UUID と表示名の写しだけ)。利用者の個人データ (名前・チャット・メールアドレスなど) が画面に出るアプリでは、
  ライブレビューを開発用のビルドに限る。写ってしまった画像は `DELETE …/images/:shotId` で消す。
  消えるのは画像だけで、注釈・DOM の `text`・断片の本文は残る (消すには、タスクを `rejected` にして断片を人が直す)。
- ビルドは既定 OFF、実行時も `Config.enabled` が偽なら何も確保しない (窓・スレッド・ファイルを作らない)。

## 12. リポごとの仕様書とテスト

| リポ | 仕様書 | テスト (書く。実行の可否は各セッションの指示に従う) |
|---|---|---|
| Pictor | `spec/feature/world-clock.md`、`engine-core` の所属 | `WorldClock` の単体 (倍率・停止・累積・非有限)、既定で変わらないこと |
| Ergo | `spec/feature/module/world_time.md` の更新、`spec/module/live_review.md`、`spec/module/tela_layer.md`、`module_list.md` / `.yaml`、`spec/domains/` | world_time: 停止中の効果の凍結・要求の独立・既存テスト。live_review: 状態遷移と要求の解放、線の簡約、消しゴム、本文の golden、上限、outbox の再送、C の橋 |
| Praeforma | `spec/feature/live-review.md`、`spec/schema/spec-revision-tasks.md`、`spec/interface/api/README.md`、`native-migration.md` の対象 | 検証 (上限・不正な座標・画像の種類)、冪等と 409、トランザクション、状態遷移、所属、断片の本文、ライブラリの純関数 (簡約・セレクタ・本文) |
| Actio | `spec/feature/backlog-planning.md` に節を追加 | クライアントのスキーマ、冪等な登録 (同時の 2 件)、閉じたタスクの拒否、書き戻しの分岐と失敗の扱い、書き込みの `Origin` |
| Majyuyo | `spec/feature/live-review.md`、`spec/design.md` と `spec/restructure.md` の該当箇所、`CLAUDE.md` の 1 行、`spec/domains/`、契約 (`contracts/`) | §16.8 の表 |

追加で書くテストの観点 (レビューで足したもの): world_time は「停止中の `force_stop()` で 0 が通知される」と無効版。live_review は送信結果ごとの outbox の扱いと上限、入力の振り分け (赤入れ中は全部・通常時はツールバーの上だけ)、撮影の時間切れ。
Praeforma は断片の本文の上限ちょうどと超過、知らない `layoutId`、画像の合計の上限と保存量の上限、画像の削除、`open → rejected`、生のバイト列での冪等。

## 13. 実装の分担と順序

1 つの委託で 1 PR。大きいリポは順番のある複数のタスクに分ける (Ergo は 4 つ、Praeforma は 3 つ)。「AI 実装は 1 PR に集約」は 1 つのタスクについての決まりなので、タスクを分けて登録する。
データ契約 (§7) と API (§8.2) はこの文書で固定するので、①・②a・③a は並行できる。どの作業ツリーも origin/main から作る。

| 順 | PR | 内容 | 前提 |
|---|---|---|---|
| ① | Pictor | §4 | なし |
| ②a | Ergo: world_time | §3 (拡張・無効版・integrate-modules の文書・`compose_loop` の `--check`) | なし (Pictor の `WorldClock` には依存しない) |
| ⓪ | Tela: `.ttc` のフォント | `Tela::Pictor` が TrueType コレクションを読めるようにする (Windows の標準の日本語フォントは `.ttc`。§16.5) | なし |
| ②a2 | Ergo: 入力の遮断 | `ergo_input` に遮断の要求 (§5.5、EG-IN-1〜5)。`spec/feature/module/input.md` を更新。テストつき | なし (②a と並行できる) |
| ②b | Ergo: core | §5 の core と `_http`、C の橋 (§5.4)、EG-LR-7、配置の指摘と `ILayoutEditor` (§17)。窓を開かないテストつき。`layout` の指摘の送信は `Config` の既定で無効 (③c が Pf に入ってから有効にする。それより前の Pf は `layout` を 400 で拒み、400 は送り直さない決まりなので提出が失敗のまま残る) | ②a |
| ②c | Ergo: UI と面 | `cmake/ErgoTela.cmake` への配線の移動、`_ui` (入力の受け口・焼き込み・JPEG・配置ツール)、`_surface`、`ergo_live_review_input` (§5.5) | ②b・②a2・⓪ |
| ②d | Ergo: Vulkan のレイヤー | `ergo_tela_layer` への移動、`_overlay` (`attach_glfw` を含む)、`ergo_ui_kit` の矩形の上書き (§17.2)、`_ui_kit` (境界と `ILayoutEditor`)、窓を開いて確かめるホスト `examples/live_review_demo` (Pf のシーン 1 つと同じ ID の部品を持たせ、受入条件 11 を確かめられるようにする) | ②c |
| ③a | Praeforma (Node): サーバーと画面 | §7・§8.1〜8.4・§8.6 | なし |
| ③b | Praeforma: ブラウザ用ライブラリ | §8.5 (`createErgoWasmHost`・配置ツール・`createDomLayoutHost` を含む) | ③a (契約は §7・§17.3 で固定してあるので ③c と並行できる) |
| ③c | Praeforma (Node): 配置の指摘 | §17.4・§17.5 (`kind: layout` の検証・断片と画面の表示・「シーンに反映」) | ③a |
| ④ | Actio | §9 | ③a の API (この文書の契約で実装し、③a のマージ後に結合を確かめる) |
| ⑤ | Praeforma (C++) | §8.7 (「シーンに反映」のルートも移す) | ③c がリモートの main に入っていること (2 回に分けて移さない) |
| ⑥ | Majyuyo | §16 | ⓪・②a〜②c と ③a〜③c がマージされ、隣の checkout (ローカルの main) に入っていること |

Majyuyo (⑥) に要るのは ②c までで、②d (Vulkan で描く Ergo のホスト向け) は待たない。

受入条件 (全体):

1. Ergo のホスト (`examples/live_review_demo`) と Majyuyo で、停止ボタンを押すとシミュレーションと演出が止まり画面が静止する。再生で続きから動く。ヒットストップの途中で止めても、再開後に残り時間ぶん続く。
2. 修正ボタンで赤入れモードに入り、設定どおりに自動停止する / しない。
3. 選択 (境界への吸着と自由矩形)・赤ペン・消しゴムが動き、選択と赤ペンの操作ごとに注釈を入れられる。
4. 指摘が 0 件のとき「修正を提出」は出ない。1 件以上で出て、押すと Pf に仕様修正タスクが 1 件できる。同じ提出を送り直しても 1 件のまま。
5. Pf の画面と API で、指摘の位置・対象・注釈と画像を確認できる。画像が無くても位置と対象が分かる。
6. Actio の計画画面から仕様修正タスクをバックログへ登録でき、Pf 側に参照が残る。API だけでも取得・着手・完了ができる。
7. ブラウザのアプリで、同じ操作 (DOM の境界の選択を含む) と同じ登録ができる。停止は、アプリが `host.pause` を渡したときに全体が止まる。
   渡さず `createDomTimeHost()` を使ったときに止まるのは CSS / Web Animations とメディアだけ。
8. Majyuyo の配る版 (ブラウザ版とデスクトップ版) で、設定を入れると 1〜4 が動き、設定が無ければライブレビューは現れず、どこにもつながない (§16.7)。
   ブラウザ版は査読者の鍵を入れた人にだけ現れる。デスクトップ版は標準の Windows 11 (追加のフォントなし) で UI が出る。注釈の入力欄で Enter・空白・`s`・`m` を打っても、ページは進まず文字が入る。
9. 1920×1080 で赤ペンを引いているあいだのフレーム時間を測り、結果を PR に書く (測るかどうかは各セッションの指示に従う)。Majyuyo のデスクトップ版 (1920×1080・表示倍率 150%) でも測る。
10. 配置ツールで UI の部品を動かす / 大きさを変えると、アプリの画面がその場で変わる (停止中でも変わる)。1 件ずつ元に戻せ、まとめても戻せる。アプリを起動し直すと試し置きは残っていない。
11. 提出したタスクに前後の位置が数値で残り、Pf の画面で前後を見比べられる。Pf のシーンに結び付いた部品は、Pf の画面の「シーンに反映」でシーンの位置が変わる。
12. 赤入れモードのあいだ、ゲームへの入力が全部止まる: キー・マウス・ホイール・タッチ・ゲームパッド・文字のどれもゲームに届かず、押しっぱなしで入っても動きが残らず、赤入れを閉じた操作がゲームに漏れない。自動停止が OFF でも同じ (§5.5)。

## 14. 確認したこと・確認したいこと

2026-12-22 に neco が既定の案を了承した (「あってるそれでOK」)。設計レビュー (Opus) も Q1〜Q5 に同じ見解。

| # | 問い | 決まり |
|---|---|---|
| Q1 | 「ジャンプ」の意味 | 確定: アプリが登録した画面・シーン・チェックポイントへ移る (Pf のシーンと対応付けられる) |
| Q2 | スクリーンショットの形 | 確定: 指摘を焼き込んだ 1 ショット 1 枚の JPEG。焼き込み前の画像は持たない |
| Q3 | 断片の自動登録 (D8) | 確定: 登録する |
| Q4 | C++ 版 (Pf) の扱い (D9) | 確定: Node 版の後に別 PR で移す |
| Q5 | Unity (UPM) への組み込み | 確定: 今回は対象外 (依頼は Ergo 経由のプラグイン)。データ契約は `engine: unity` を受けられる形にしてある |
| Q6 | 依頼の「画面配置をリアルタイムに更新」は今回の範囲か | 確定 (2026-12-22 neco「今回やる」): 入れる。作りは §17。配置の正本をどこに置くかの指定は無かったので、D13 の案 (試し置き + 数値の指摘。正本は提出では変えない) で進める。違う場合は §17 を直す |

## 15. やらないこと

- コマ送り・巻き戻し・録画。`ergo_scenario` (試遊の記録と再生検証) とは連携しない。
- 試し置きをアプリの資源 (レイアウトのファイル・コード) へ書き戻すこと。試し置きはプロセスの中だけで、資源の変更は仕様修正タスクを処理する側が行う (§17)。
- Pf のシーンを編集したら動いているアプリがその場で変わる、という逆向きの反映 (アプリが配置を Pf から読む作りになってから別に設計する)。
- Pf のタスクと Actio のタスクの完了の自動同期。
- 赤入れの共同編集、他の人の赤入れのアプリ内表示。
- `object_feedback` (方針で中心から外れた機能) の改修や移行。

## 16. Majyuyo への組み込み

追加の依頼 (2026-12-22, neco): Majyuyo の配信ビルドに Pf の SDK を入れて動かせるようにする。ブラウザ (WebUI) でもデスクトップ (Tela) でも動くこと。

### 16.1 Majyuyo の今の作り (`3cbfe59` で確かめたこと)

- Ergo の描画を使っていない。ブラウザ版は C++ → wasm (WebGL2)、デスクトップ版は Win32 + OpenGL 3.3 で、同じゲーム本体 (`web/src`) を動かす。
  どちらも 1 フレームに 1 回 `GameApp::frame(幅, 高さ, dt)` を呼び、時間は `dt` だけで進む (`web/src/main.cpp`、`desktop/src/main.cpp`)。
- 画面はすべて C++ が canvas / 窓に描く。DOM の部品は無いので、選択ツールが吸い付く境界はゲーム本体から出す必要がある。
- 開発用の道具 (Ergo Studio のつなぎ `MJ_STUDIO_LINK`、Ingenium `MJ_INGENIUM_ADAPTER`) は「hooks のヘッダ + ビルドのオプション、OFF なら空」の形で入っていて、配る版には入らない。
- サーバーは Portus (C++)。合言葉を通った session にだけ wasm・素材・物語 API を出す。外向きの HTTP は Portus の fetch (`cpp/src/net/fetch.cpp`) がある。
- デスクトップ版は `majyuyo.exe` 1 つで動き、通信しない。
- 守っている決まり: 画面と進行を HTML/JS で作らない / 台本と攻略表はサーバーだけ / 選択肢の id・正解・種類をクライアントへ出さない / 配る前に平文の検査。

### 16.2 構成

```
[ブラウザ版]                                         [デスクトップ版]
 wasm: ergo_world_time + ergo_live_review (core)      majyuyo.exe: ergo_world_time + ergo_live_review (core)
   └ C の橋 (§5.4)                                       + _ui + _surface (Tela の CPU 描画)
 browser-live-review (DOM を canvas に重ねる)            └ 面を OpenGL のテクスチャにして最前面に貼る
   └ createErgoWasmHost(Module)                          └ 送信は WinHTTP (ITransport の実装)
        │ POST /api/review/revision-tasks (同じ origin)        │ POST (設定された Pf の URL へ直接)
        ▼                                                     │
 Majyuyo のサーバー (Portus): 中継 ────────────────────────────┴──▶ [Praeforma]
```

- ゲーム本体に足すもの (両方の版で共通、`web/src/review/`): 時間 (`ergo_world_time` の `advance`)、境界・ジャンプ・シーンの供給口。
- ビルドのオプション `MJ_LIVE_REVIEW`、既定 ON (配る版に入れる)。ON のとき隣の `Ergo` の checkout が要る。デスクトップ版は `Tela` と `Pictor` も要る。
  ON なのに隣の checkout が無いときは configure を止め、足りないリポと `-DMJ_LIVE_REVIEW=OFF` を案内する (黙って無効にしない。配る版から機能が抜けたことに気付けなくなる)。
- Ergo の取り込み: `ERGO_MODULE_SET=mechanics` と `ERGO_BUILD_LIVE_REVIEW=ON` を設定してから `add_subdirectory(... EXCLUDE_FROM_ALL)`。リンクするのは上の図のターゲットだけ。
  `MJ_STUDIO_LINK` も Ergo を取り込むので、`if(NOT TARGET ergo_world_time)` で 1 回だけにする (両方 ON のときは Studio の側の構成で取り込み、ライブレビューのターゲットを足す)。
  ブラウザ版は `-pthread` をコンパイルの設定に入れた後で取り込む (Ergo の側のオブジェクトにも付くように)。Majyuyo は例外を切ってビルドするので、EG-LR-7 の「例外を使わない」が前提。
  デスクトップ版のソースの一覧 (glob) に `web/src/review/*.cpp` を足す。
- デスクトップ版の Pictor: `Tela::Pictor` は Pictor 本体のライブラリをリンクする。Majyuyo が持つ写し (`engine/pictor` の文字描画の部分) と同じ記号が 2 つになるので、
  `MJ_LIVE_REVIEW=ON` のデスクトップ版は写しをコンパイルせず、隣の Pictor 本体をリンクする (ブラウザ版は今のまま写しを使う)。
  写しと本体の版が違えば configure を止める (`tools/sync-pictor.mjs` が残している版と、隣の checkout の HEAD を比べる)。先に写しを今の Pictor に合わせ直す。
  ランタイムは今のデスクトップ版と同じ静的リンク (`/MT`) に、Ergo・Tela・Pictor のターゲットも揃える。
  影響: デスクトップ版の文字の見た目は、写しを合わせ直した時点の Pictor の描き方になる。合わせ直しは別の PR で先に行い、見た目の差をそこで確かめる。

### 16.3 時間 (停止)

- メインループで `dt` を `ergo::world_time` の `advance(real_dt)` に通し、`world_dt` を `GameApp::frame` に渡す。デスクトップ版は今の `studio_frame(dt)` の結果を `advance` に渡す。
- 停止中も毎フレーム描く (`dt = 0`)。入力は、赤入れモードでなければゲームへ届く (EG-LR-4 と同じ。止めたままクリックすればページは進む)。
- 赤入れモードのあいだ、ゲームは入力を受けない。ブラウザ版は window の capture の段でキーとポインタを取って `preventDefault` しているので (`web/src/platform/input.cpp`)、
  入力の取り合いの状態 (§5.4 の `set_input_capture`) を `platform/input` に持たせ、`all` のあいだ `on_key_down` / `on_key_up` / `on_mouse_*` / `on_wheel` は何もせず `EM_FALSE` を返す。
  タッチ (`on_touch_*`) も同じ。`pointer` のあいだはポインタとタッチだけを同じ扱いにする。
- デスクトップ版: 窓のメッセージは §16.5 の「先に `ReviewUi` へ渡す」で止まる。ゲームパッド (`desktop/src/gamepad.cpp` が毎フレーム読んでイベントを作る) は窓のメッセージを通らないので、
  `IInputGate` を実装して、遮断中は `gamepad_poll` がイベントを作らないようにする (読み取りは続け、入るときに押されていたボタンは「離した」を 1 回流し、出るときは一度離されるまで無視する。EG-IN-2・3 と同じ)。
  キーとマウスも同じ扱いにする (入るときに押されていたキーの「離した」を流す)。両方の版で、決まりは共通の `web/src/review/` に 1 か所だけ書く。
- `dt` に依らず進む物: ブラウザ版の映像 (`<video>`) は停止に合わせて一時停止する。音 (Sonus)・読み上げは止めない (§3.4 の決まり)。
- 録画や Ingenium が動く実行 (`--battle-demo` の記録など) ではライブレビューを開かない (撮った画に UI を写さないため)。

### 16.4 ブラウザ版

- wasm に core をリンクし、C の橋を `EMSCRIPTEN_KEEPALIVE` で出す。
- UI は Pf の `libraries/browser-live-review/` (§8.5)。`scripts/site/build-web.mjs` が隣の `Praeforma` の checkout から `dist/web/review/` に置く
  (`data/sources.json` に 1 件足す。無ければ置かず、ライブレビューは無効になる)。静的配信の型 (契約 C-9) に `.mjs` を足す。
- `web/index.html` は変えない。起動時に C++ がサーバーの `GET /api/review/config` を読み、`enabled` が真のときだけ `review/index.mjs` を動的に読み込んで
  `mountPraeformaLiveReview({ host: createErgoWasmHost(Module, { canvas }), submitUrl: '/api/review/revision-tasks', app })` を呼ぶ。
- 境界は `host.boundariesAt` (C の橋) から取る。注釈の入力欄は DOM なので、日本語入力は変換中の表示も含めてブラウザに任せられる。
- 撮影: C の橋の要求を受けた次のフレームで、描画の直後に `glReadPixels` する (canvas は描画バッファを保持しない設定なので、後からは読めない)。焼き込みと JPEG 化はライブラリが行う。
  読むのはステージの矩形だけで、上下を反転して渡す。リンクの設定は §5.4 (`_malloc`・`_free`・`HEAPU8`、`HEAPU8.slice` での写し取り)。
- 座標: 境界の受け皿はステージ座標 (1280×720) で持ち、C の橋が CSS px に直す。`viewport()` はステージの矩形 (窓の余白を含めない。§6.3)。
- `dist/web/review/` の配信: サーバーは、査読者の印 (§16.7) が付いた session にだけこのパスを返す (それ以外は 404)。
- 「画面と進行を HTML/JS で作らない」との関係: ライブレビューの UI は作品の画面でも進行でもなく、査読の道具。neco の指示 (2026-12-22「WebUI でも動く」) による例外として、Majyuyo の `CLAUDE.md` に 1 行書く。

### 16.5 デスクトップ版

- `ReviewUi` (`_ui`) と `_surface` を使う。`app->frame` の後、撮影の要求があれば `glReadPixels` し、その後で面を 1 枚のテクスチャとして最前面に貼ってから `SwapBuffers` する。
  テクスチャの更新は面が変わったフレームだけ (EG-LR-8)。
  - 面は premultiplied の BGRA8。OpenGL 3.3 core には RGBA として上げ、貼るシェーダで `.bgra` に入れ替える。合成は `glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)`。
  - 貼る前に GL の状態 (プログラム・VAO・テクスチャの束縛・ブレンド・深度・シザー・ビューポート・`GL_UNPACK_ALIGNMENT`) を控え、貼った後に戻す。
  - 面の大きさは窓のクライアント領域の px。表示倍率 (DPI) は `Config::scale` に渡し、UI の大きさをそれで決める。`WM_DPICHANGED` と窓の大きさの変更で面を作り直す。
  - いま引いている線は面に入れず、`ReviewUi::live_stroke()` の折れ線を Majyuyo の GL で直接描く (EG-LR-8。1920×1080 の面を毎フレーム上げ直さないため)。
  - ドラッグのあいだは `SetCapture` して、窓の外へ出ても線と配置の操作が切れないようにする。
- 入力: 窓のメッセージ (ポインタ・キー・`WM_CHAR`) を先に `ReviewUi` へ渡し、使われなかったものだけを今の `win_input` に流す。変換中の文字は OS の IME の窓に出る。
- フォント: Windows のシステムフォントから日本語を持つ TrueType を実行時に探して `Config::font_path` に渡す (配る物にフォントを足さない)。
  探す順は `YuGothM.ttc` → `meiryo.ttc` → `msgothic.ttc` → `BIZ-UDGothicR.ttc` (`%WINDIR%\Fonts`)。Windows の標準の日本語フォントは TrueType コレクション (`.ttc`) で、
  Tela は ⓪ の PR (§13) からこれを読める (先頭の書体を使う)。CFF の輪郭のフォントは読めない。読める物が無い・読めなかったときは、理由を 1 行記録してライブレビューを出さない (EG-LR-8 の例外の扱い)。
- 送信: `ITransport` を WinHTTP で実装する (`desktop/review/`)。理由: `ergo_live_review_http` は curl を要り、「`majyuyo.exe` 1 つで動く」が崩れる。WinHTTP は OS にある。§11 の決まり (送信先の制限・リダイレクトを追わない・10 秒) は同じ。
- 設定: `%LOCALAPPDATA%\Majyuyo\review.json` の `{ "praeformaUrl", "projectId", "autoPause" }`。環境変数 `MAJYUYO_REVIEW_PRAEFORMA_URL` / `MAJYUYO_REVIEW_PROJECT` があればそちらを使う。
  トークンは環境変数 `MAJYUYO_REVIEW_TOKEN` だけ (ファイルに書かない)。未送信の保管は `%LOCALAPPDATA%\Majyuyo\review\outbox\`。
- 限界: Pf が loopback で動く構成では、配った `majyuyo.exe` から neco の Pf へは届かない。離れた場所の査読者はブラウザ版を使う。

### 16.6 境界・シーン・ジャンプ

- 境界: `scene::DrawContext` に任意の受け皿 (`ReviewRegions*`、無効なら null) を足し、部品が描くときに矩形 (ステージ座標 1280×720) を報告する。
  受け皿は `shared/review_regions.{h,cpp}` に置く (描画に依存しない。後に描いた物を手前として、内側 → 外側の順に返す)。
  最初に対応する部品: メッセージ窓・話者名・立ち絵・地の文・選択肢 (表示順の番号)・右上のボタン (スキップ / メニュー / 音)・タイトルの項目・章の一覧・図 (Gen5) のノード・背景。
  バトルは HUD の部品と主な登場物の画面上の外接矩形。足りない部品は、指摘を受けながら足す。
- 境界に入れる値 (MJ-LR-2): `id` は決まった語彙から作る (`msg/window`・`msg/speaker`・`narration`・`portrait/left`・`portrait/right`・`choice/<表示順の番号>`・`hud/skip`・`hud/menu`・`hud/sound`・
  `title/item/<番号>`・`chapters/item/<番号>`・`map/node/<表示順の番号>`・`background`・`city`・`battle/hud/<部品>`・`battle/enemy/<表示順の番号>`・`battle/ally/<表示順の番号>`)。語彙は `shared/review_regions.h` に列挙で持つ。
  `label` は画面に出ている文字だけ (80 文字まで)。文字の無い部品は語彙の日本語名 (「立ち絵 (左)」など)。`attrs` は付けない。
  素材のファイル名、3D の object・mesh・材質の名前、図や台本の内部の ID、選択肢の id は、どこにも入れない。
- シーン: `name` は読んでいる位置 (例「第 2 章 34 頁」「タイトル」「章を選ぶ」)、`frameId` はその位置の記号。`layoutId` は付けない (Pf に Majyuyo の画面のレイアウトを作っていない)。
- 配置 (§17): 受け皿に上書きの表を持たせ、矩形で置いている部品は描くときに `placed(id, 既定の矩形)` で位置を引く。上書きの鍵は (画面の種類, 境界の `id`) で、頁をめくっても同じ種類の画面なら残り、別の種類の画面の同じ名前の部品には効かない。最初に対応する部品はメッセージ窓・話者名・立ち絵・選択肢・右上のボタン・タイトルの項目。
  対応していない部品は動かせない (選択と赤ペンは使える)。`host.unit` は `stage-1280x720`。正本は Majyuyo のコードと `data/stage.json` で、直すのは仕様修正タスクを処理する側。
- ジャンプ: 行き先は「章を選ぶ」で選べる章と同じ一覧、移り方も同じ経路 (ブラウザ版はサーバーの許可を通る)。新しい抜け道を作らない。
- `app`: `{ name: "Majyuyo", build: <版>, platform: "web" | "windows", engine: "web" | "ergo" }`。

### 16.7 サーバーの中継 (ブラウザ版)

| Method | Path | 内容 |
|---|---|---|
| POST | `/api/review/unlock` | `{ key }` が査読者の鍵と合えば、その session に査読者の印を付ける。合わなければ 403 (回数の制限は合言葉の入口と同じ決まり) |
| GET | `/api/review/config` | `{ enabled, autoPause }`。設定が無い・ライブラリが `dist/web` に無い・session に査読者の印が無いときは `enabled: false` |
| POST | `/api/review/revision-tasks` | 本文 (`pf-live-review/1`) を Pf の `POST /api/projects/<設定のプロジェクト>/revision-tasks` へ送り、結果を返す |

- 設定は環境変数: `MAJYUYO_REVIEW_PRAEFORMA_URL`・`MAJYUYO_REVIEW_PROJECT`・`MAJYUYO_REVIEW_KEY` (査読者の鍵。Vault。3 つともあるときだけ有効)、任意で `MAJYUYO_REVIEW_TOKEN` (Vault)。
  査読者の鍵の値はコード・リポ・ログ・PR に書かない (合言葉と同じ扱い)。鍵を入れる画面は作らず、査読者は URL の `#review=<鍵>` で開く (C++ が起動時に fragment を読んで `unlock` へ送り、fragment を消す。fragment はサーバーへ送られない)。
  値の渡し方は Actio の `PRAEFORMA_URL` と同じ (Excubitor の設定から。コードとリポに書かない)。入れるのは人。既定は未設定 = 無効。
- **MJ-LR-1 (無効なら何も無い)**: 設定が無ければ、ブラウザ版はライブラリを読み込まず、POST は 404。デスクトップ版は UI・スレッド・ファイル・接続を作らない。
- **MJ-LR-2 (出してよい情報)**: 境界の `id` / `label` / `attrs` とシーンに入れるのは、その時点で読者の画面に出ている物の名前・文字と、読んでいる位置だけ。
  選択肢の id・正解・種類、まだ読んでいない頁、攻略表の内容を入れない。デスクトップ版も、画面に出す頁 (`story/page_view`) を通った値だけを使う。
- **MJ-LR-3 (中継は 1 本)**: 中継するのは登録の POST だけ。Pf の一覧・詳細・画像・状態の変更は中継しない。プロジェクトはサーバーの設定で決まり、クライアントは指定できない。
- **MJ-LR-4 (通す条件)**: 合言葉を通り、かつ査読者の印が付いた session で、今の物語 API と同じ Origin の照合を通った要求だけ (POST は `Origin` が無ければ断る)。印の無い session の POST は 404。
  本文は 8 MiB まで (Portus の全体の上限 16 KiB は変えず、このルートにだけ上限を付ける)、session ごとに 1 分 6 件まで、サーバー全体で 1 分 20 件まで、同時に処理するのはサーバー全体で 2 件まで。
  超えたら 413 / 429。Pf に届かない・時間切れ (10 秒) は 502。サーバーは送り直さない (送り直すのはクライアントで、同じバイト列なら Pf が 1 件にまとめる)。
- **MJ-LR-5 (本文に触らない)**: 受け取ったバイト列をそのまま Pf へ送る (PF-LR-1 の冪等は生のバイト列で判定する)。Pf へは `Origin: <Pf の origin>` を付ける。
  サーバーは本文を保存せず、ログには件数と結果のコードだけを出す。クライアントへ返すのは `{ task: { id, title }, replayed, warnings }` と状態コードだけ。
- **MJ-LR-6 (配る物の検査)**: `mj_plaintext_check` と `dist/web` の文字列検索は今のまま通る。配る物に Pf の URL・プロジェクト・トークンは入らない (実行時の設定)。
- 中継の処理は物語 API の応答を塞がない。Portus の `fetch` は同期だけなので、中継は専用の作業スレッド (2 本) で行い、受け付けたスレッドは結果を待つあいだ他の要求を塞がない形にする
  (Portus の `worker_threads` の数と、待ちの持ち方は実装のときに Portus の今の作りに合わせて仕様書に書く。2 件を超えた要求は待たせず 429)。
- 画像には読者の画面がそのまま写る。伏せる語 (`MAJYUYO_REDACT_TERMS`) は画面に出る前に伏せてあるので、画像にも出ない。Majyuyo の画面に利用者の個人データは出ない (§11 の前提を満たす)。

### 16.8 仕様書・テスト・書き換える決まり

| 置き場所 | 内容 |
|---|---|
| `spec/feature/live-review.md` | この節を写す。MJ-LR-1〜6 |
| `spec/design.md`・`README.md` | デスクトップ版の「通信しない」を「ライブレビューの設定が無ければ通信しない」に、ビルドに要る物 (Ergo・Tela) を追記 |
| `spec/restructure.md` | 段階 4 の「配る版には Ergo のコードも接続も入らない」を、Studio のつなぎについての決まりに限定し、ライブレビュー (`ergo_world_time`・`ergo_live_review`) は配る版に入ると書く |
| `CLAUDE.md` | ブラウザ版のライブレビューの UI は HTML/JS の例外、と 1 行 |
| テスト (書く。実行は指示があるときだけ) | 境界の受け皿 (順序・座標の変換・空・上書きの鍵)、MJ-LR-2 (選択肢の頁の境界に id が出ない・語彙の外の `id` が作れない・`label` に素材名が入らない)、入力の取り合い (`all` のあいだキーとポインタがゲームへ届かず `preventDefault` もしない)、中継 (無効 404・session なし・査読者の印なし 404・鍵違い 403・Origin 違い / 無し・413・429 (session と全体)・バイト列が変わらない・502・返す項目)、`review/` の配信 (印なし 404)、デスクトップの設定 (無い / 不正な URL で無効)、フォントが無いとき UI を出さない、停止中の `dt = 0` |
| 契約 (`contracts/`、Augur) | MJ-LR-2 と MJ-LR-5 を観測できる形で足す |

ビルドは Lorica (`mj_harden`) を通し、コンパイラは clang。

## 17. 配置をその場で書き換える (試し置き)

追加の回答 (2026-12-22, neco): 依頼の「WYSIWYG 的操作で画面配置をリアルタイムに更新」も今回の範囲に入れる。

### 17.1 考え方 (D13)

```
配置ツールで動かす ──▶ アプリの中の上書き (試し置き)        … その場で画面が変わる。プロセスの中だけ
        │
        └─ 確定 ─────▶ 指摘 kind: layout (前後の位置を数値で) … 提出すると仕様修正タスクに入る
                                │
                                ├─ Pf のシーンに結び付いた部品 ─▶ Pf の画面で人が「シーンに反映」 … Pf のシーンの位置が変わる
                                └─ それ以外 ──────────────────▶ タスクを処理する側がアプリの資源を直す
```

- 「更新」はアプリの画面をその場で変えること。変えるのはプロセスの中の上書きで、アプリのファイルもコードも書き換えない。
- 配置の正本は今ある場所のまま: Pf のシーン (シーンエディタの `CanvasElement` の `x` / `y` / `width` / `height`)、またはアプリの資源。
  提出しただけでは正本は変わらない。

### 17.2 アプリ内 (Ergo の core と `_ui`、ブラウザ用ライブラリ)

- ホストが `ILayoutEditor` (§5.2) を渡したときだけ配置ツールが出る。`editable()` が偽の境界は選べても動かせない (理由を 1 行出す)。
- 動かしているあいだ、ポインタが動くたびに `apply(target_id, 矩形)` を呼ぶ。座標はビューポートの論理 px。ホストは次のフレームからその位置で描く。
  上書きの鍵は (シーン, `target_id`)。同じ `id` が別のシーンにあっても、そこには効かない。シーンが変わっても上書きは消さず、そのシーンに戻れば効く。
- **EG-LR-9**: 上書きはプロセスの中だけ。ホストの `apply` はファイルも設定も書かない。ライブレビューを無効にして起動すれば、上書きは何も無い。
- **EG-LR-10**: `apply` が空を返したら (断った)、UI は直前の位置に戻し、その操作から指摘を作らない。
- **EG-LR-11**: 停止中でも `apply` はその場で反映される (ホストは配置をワールド時間に依らず引き直す)。
- **EG-LR-12**: 1 つの部品につき `layout` の指摘は 1 件。同じ部品をもう一度動かすと、`rect` (最初の位置) はそのままで `toRect` だけが変わる。元の位置に戻ったら指摘は消える。
- 元に戻す: 指摘ごとの「元に戻す」と消しゴムは `revert(target_id)` を呼んで指摘を消す。「破棄」は全部の上書きを外す。
- 提出が成功した後も上書きは残す (直した後の見た目のまま確かめ続けられる)。ツールバーに「試し置き N 件」と「全部元に戻す」を出す。
- 画像: `layout` の指摘は配置のショット (§6.3) に付ける。確定したとき、配置のショットの画像だけを撮り直す (動かした後の画面)。焼き込みは、元の位置を破線の枠、動かした先を実線の枠、間を矢印で描く。
  選択・赤ペンの指摘は元のショットのまま変えない (配置のショットへ付け替えない)。配置ツールを使った後に付けた選択・赤ペンは、その時点の画面で新しいショットを作る。
- `host` (§7 の任意の項目) には、ホストが返したアプリ自身の座標系での前後を入れる (正規化値の丸めで 1 px ずれないように)。
  `Boundary` に任意の `host_rect` と `host_unit` を足す (動かす前の値)。動かした後の値は `apply` の戻り値 (`HostRect`)。
- `_ui_kit` は `ergo_ui_kit` の木に対する `ILayoutEditor` を出す (ノードの矩形の上書き)。今の `ergo_ui_kit` に上書きの口は無いので、②d の PR で
  `UIContext::set_rect_override(path, Rect)` / `clear_rect_override(path)` / `clear_rect_overrides()` を足す (レイアウトの計算の後に当てる。上書きが 1 件も無ければ今と同じ結果で、追加の処理は表の空の判定だけ)。
- ブラウザ用ライブラリは `host.layout` (§8.5)。C の橋 (§5.4) にも同じ 3 つを出す。

### 17.3 データ契約への追加

`pf-live-review/1` のまま、指摘の種類を 1 つ足す (まだどこにも配っていないので版は上げない)。決まりは §7 の表の `layout` の行。

```json
{ "id": "a3", "shotId": "s1", "kind": "layout", "note": "HP バーを左上へ寄せる",
  "target": { "kind": "ui", "id": "hud/hp_bar", "path": "hud/hp_bar", "label": "HP Bar", "attrs": { "pfId": "el_01J…" } },
  "rect": [120, 80, 2400, 300], "toRect": [60, 60, 2400, 300],
  "host": { "unit": "px", "from": [23, 9, 461, 32], "to": [12, 6, 461, 32] } }
```

### 17.4 Praeforma: 受け取りと表示 (③c)

- 検証に `layout` を足す (`shared/live-review.ts`)。直す場所: 指摘の strict union (種類を足す)、`annotationLine` (断片の行)、`RevisionShot.tsx` と `RevisionShotSketch.tsx` (種類ごとの分岐。知らない種類は「その他」として注釈だけ出す形にしておく)。断片の本文の行は `N. [配置: <label>] (x, y, w, h) → (x, y, w, h) <注釈>` (数値は `host` があればそれ、無ければ正規化値)。
- 詳細の画面: 画像が無いショットの SVG に、元の位置 (破線)・動かした先 (実線)・矢印を描く。指摘の一覧に前後の数値と差 (Δx・Δy・Δw・Δh) を出す。
- Actio のタスクの本文 (§9) にも同じ行を出す。

### 17.5 Praeforma: 「シーンに反映」(③c)

Pf のシーンに結び付いた部品だけ、Pf の画面から人が正本 (シーンエディタの文書) へ反映できる。

| Method | Path | 権限 | 内容 |
|---|---|---|---|
| POST | `/api/projects/:pid/revision-tasks/:tid/annotations/:aid/apply-to-scene` | シーンの保存と同じ (owner / planner) | `{ expectedRevision (タスク), expectedSceneRevision }`。その指摘の `toRect` をシーンの部品の位置にする |

- 結び付きの条件: ショットの `scene.layoutId` がこのプロジェクトのシーンで、`scene.frameId` がその文書のフレーム (`CanvasFrame`) で、そのフレームの部品 (`CanvasElement`) のうち
  `dynamic.source` が `target.id` と同じ物がちょうど 1 つある。無ければ `target.attrs.pfId` が部品の `id` と同じ物。
  どれかが欠けた・2 つ以上あるときは 409 `revision_layout_not_linked` (ボタンは出さず、理由を表示する)。
- 位置の計算: 部品の `x` / `y` / `width` / `height` はフレームの中の座標なので、`x = round(toRect.x / 10000 × frame.width)`、`y = round(toRect.y / 10000 × frame.height)`、幅と高さも同じ
  (ショットの `viewport` の px ではなく、フレームの大きさを掛ける)。ショットの `viewport` とフレームの縦横比が 1% を超えて違えば 409 `revision_layout_aspect_mismatch` (別の画面の比率で撮った指摘を当てない)。
  回転・拡大などの変形が付いた部品は 409 `revision_layout_not_linked` (矩形だけでは決まらない)。
- 順序と一括: (1) タスクの行をロックして `expectedRevision` と `layout_applied` を確かめる → (2) シーンを読み、`expectedSceneRevision` と結び付きを確かめ、変えた後の文書を既存の検査 (`sceneSaveSchema`・`assertSceneLayerReferences`) に通す →
  (3) シーンを書く → (4) タスクの `layout_applied` を書く。この 4 つを 1 つのトランザクション (`runDualTransaction`) で行う。`persistScene` に、呼び出し側のトランザクションを受け取る形を足す (今の呼び出しは変えない)。
- C++ 構成 (シーンの読み書きを C++ へ転送している構成): Node からは同じトランザクションにできないので、⑤ が入るまで 409 `revision_layout_apply_unavailable` を返し、画面にその理由を出す。⑤ で C++ に移すと使えるようになる (§8.7)。
- **PF-LR-6**: 反映は人が押したときだけ。提出・状態の変更・Actio への登録では起きない。
- **PF-LR-7**: シーンの文書は既存の保存と同じ道 (`persistScene`、`expected_revision`) で書く。合わなければ 409 で、シーンもタスクも何も変えない。監査 (`scene.save`) に `source: 'revision-task'`・タスクと指摘の ID を残す。
- **PF-LR-8**: 反映した指摘を、タスクの `layout_applied` (JSON: 指摘の ID・シーンの revision・時刻・人) に記録する。同じ指摘の 2 回目は 409 `revision_layout_already_applied`。
  列は新しい migration で足す (`ADD COLUMN IF NOT EXISTS layout_applied text NOT NULL DEFAULT '[]'`)。Drizzle の schema と SQLite の DDL、`spec/schema/spec-revision-tasks.md` も合わせる。
- タスクの状態は自動で変えない (反映しても `resolved` にはしない。アプリ側の修正が残っていることがある)。

### 17.6 テストの観点 (書く。実行は指示があるときだけ)

- Ergo: 配置の指摘の統合 (同じ部品の 2 回目・元の位置に戻ると消える)、`apply` が偽のとき指摘を作らない、破棄で全部 `revert` される、本文の golden (`layout` と `host`)。
- Ergo: 上書きの鍵 (別のシーンの同じ `id` に効かない)、配置のショット (選択の指摘のショットが変わらない)、`layout` の送信が既定で無効、`ergo_ui_kit` の上書き (無いとき今と同じ結果)。
- Praeforma: `layout` の検証 (`target` なし・`rect` と `toRect` が同じ・同じ部品が 2 件・`host` の形)、断片の行、反映の条件 (結び付きなし・`dynamic.source` が 2 つ・revision 違い・2 回目・権限・縦横比の違い・C++ 構成)、
  反映後のシーンの位置 (フレームの大きさを掛けた値)、途中で失敗したときシーンもタスクも変わらないこと。
- ブラウザ用ライブラリ: `createDomLayoutHost` が元の inline の値を戻すこと・元の `transform` を消さないこと、`setInputCapture` が赤入れの出入りと入力欄の focus で呼ばれること。
