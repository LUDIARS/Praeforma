# ライブレビュー (仕様修正タスク)

Actio: actio:e0f41f76-b63f-4196-bc21-6c4a8f7b9583
設計の正本: 4 リポにまたがる「ライブレビュー」設計 (2026-12-22) の §7・§8.1〜8.4・§8.6。この文書はそのうち Praeforma の Node 版サーバー・画面・共有コードの範囲を写す。
表: spec/schema/spec-revision-tasks.md

## 0. 位置づけ

- 動いているアプリの画面に、修正の指摘 (選択・赤ペンと注釈) を付けて Pf に送る。Pf では 1 回の提出を「仕様修正タスク」1 件として登録する。
- 既存の `object_feedback` は使わない。既存の `review-overlay` (仕様を見せる表示) とも API・表を共有しない。
- ブラウザ用のライブラリ (`libraries/browser-live-review/`) と C++ 版への移植は別 PR。C++ 版が入るまで Node 版が応える (`NATIVE_ROUTES` に足さない)。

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
