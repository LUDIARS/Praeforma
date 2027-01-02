# Praeforma

**UX・コアドメイン設計 ↔ 実装連携ツール** — UX scenario と use case から責務・業務ルール・
コアドメイン境界を設計し、編集可能な画面フロー、Anatomia の実装、版付きの検証証拠を
一つのプロジェクトとして繋ぐ汎用ツール。

> 命名: Latin **Praeforma** = 「前形 / 雛形 / template」。 placeholder という
> 「後で実体が入る型枠」 を作り、 designer / programmer がそこに具体物を
> 当てていく — 本ツールの本質をそのまま表す名前。 略称: **Pf**

詳細仕様: [spec/praeforma.md](spec/praeforma.md)

仕様考案・設計に集中するための次期設計: [デファードプランニング](spec/feature/deferred-planning.md)。
指示をフラグメントとして蓄積し、既存の構造化仕様とレコンストラクションで統合して版を上げる。
第一段階はフラグメント原文の保存・分類別表示・フラグメントの実装状態管理。
Ccからの自動登録、レコンストラクション、構造化仕様の実装状態管理は後続で実装する。
仕様の相談は Pf の画面ではなく、各自の Claude Code のローカルスキル `/pf-consult` で行う。

UX・コアドメイン設計: [spec/feature/ux-core-design.md](spec/feature/ux-core-design.md)

プロジェクトの「データ設計」から、データセット・項目・型・参照・保護方針と、
Cernere を含む項目ごとの論理保存先を設計できます。版付きで保存し、設計 JSON と保存先一覧を
書き出せます。詳細: [データスキーマと論理保存先](spec/feature/data-design.md)。

プロジェクトのタブ「仕様修正」で、動いているアプリの画面から送られた指摘 (ライブレビュー、`pf-live-review/1`) を
仕様修正タスクとして一覧・処理できます。登録と同時に仕様の断片も 1 件登録します。API は `/api/projects/:pid/revision-tasks`。
詳細: [ライブレビュー](spec/feature/live-review.md)。
ブラウザのアプリへの組み込みは [libraries/browser-live-review](libraries/browser-live-review/README.md) (依存なしの ES モジュール)。

仕様タブの「可視化」で、構造化仕様を状態・分類・優先度のいずれかの軸でグループ分けした図として見られます。
グループごとに表示を切り替え、その図を Tela 用ファイル (`TELA_SPEC_VIEW 1`) へ書き出せます。詳細:
[仕様書可視化ビュー](spec/feature/spec-visualization-view.md)。

Studio の関連処理グラフは `PRAEFORMA_ANATOMIA_URL`（任意で `PRAEFORMA_ANATOMIA_TOKEN`）を用いて Anatomia
の API から直接取得する。対象プロジェクトには `anatomia_repo` の設定も必要。詳細は
[Studio 仕様](spec/feature/studio.md) を参照。

C++ 版では、UX (体験の流れと感情曲線)、仕様、シーンの 3 画面を `/ui/` で開けます。画面は JSON の宣言 (MONAD) で書き、各サービスの宣言も
リポから読んで、シーンを見本の中身で確かめられます。詳細: [MONAD の画面](spec/feature/declared-frontend.md)、置き場所は [`ui/`](ui/README.md)。

## ステータス

UX・コアドメイン設計の初期実装まで完了。型検査済みで、単体・統合・動作・起動テストは未実施。

## 想定プラットフォーム

- Unity (UPM パッケージ + editor 拡張)
- WebGL (three.js / Babylon.js)
- 2D Web (Canvas / SVG)
- (将来) Godot / native mobile

## 関係

- **Ars** — ゲーム開発のアセット集積。 Praeforma は Ars のアセットを使う側
- **LUDIARS** — 認証 (Cernere) / 通知 (Nuntius) / observability (Excubitor)
  等は将来連携の余地あり (collaboration / multi-user 編集モード時)
