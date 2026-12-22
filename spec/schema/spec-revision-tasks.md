# 仕様修正タスク (ライブレビュー)

機能仕様: spec/feature/live-review.md
Actio: actio:e0f41f76-b63f-4196-bc21-6c4a8f7b9583、actio:fbe09dd1-c1e8-47c2-992d-24420f655cc3 (`layout_applied`)

断片スプリント (027) と同じく、時刻は ISO 8601 の文字列、JSON は文字列で持ち、SQLite と Postgres で同じ文を使う (`runDualTransaction`)。

## spec_revision_tasks

| 列 | 型 | 決まり |
|---|---|---|
| id | text 主キー | ULID |
| project_id | text NOT NULL → projects(id) | |
| source | text NOT NULL | `'live-review'` |
| source_event_id | text NOT NULL | 提出の `clientSubmissionId` |
| title | text NOT NULL | サーバーが作る: `「<最初のショットのシーン名。無ければアプリ名>」への指摘 N 件` |
| status | text NOT NULL 既定 `'open'` | `open` / `in_progress` / `resolved` / `rejected` (CHECK) |
| layout_id | text → layouts(id) | 最初のショットのシーン。プロジェクトに無ければ NULL |
| app | text NOT NULL | JSON (`app` をそのまま) |
| payload | text NOT NULL | JSON: 画像のバイト列を除いた `shots` と `annotations` |
| payload_sha256 | text NOT NULL | 受け取った本文の生のバイト列の SHA-256 (16 進、正規化しない) |
| annotation_count | integer NOT NULL | |
| assignee | text | 128 文字まで |
| resolution_note | text NOT NULL 既定 `''` | 4000 文字まで |
| external_ref | text | 256 文字まで。例 `actio:<task-id>` |
| fragment_id | text → spec_fragments(id) | 同じトランザクションで登録した断片 |
| revision | integer NOT NULL 既定 1 | 更新ごとに 1 足す (`expectedRevision` で照合) |
| created_by / created_at | text NOT NULL | |
| updated_by | text | |
| updated_at | text NOT NULL | |
| resolved_at | text | `resolved` / `rejected` にしたとき入れ、`open` に戻したら消す |
| layout_applied | text NOT NULL 既定 `'[]'` | JSON: シーンに反映した配置の指摘 `[{ annotationId, sceneRevision, appliedAt, appliedBy }]` (PF-LR-8、機能仕様 §6)。同じ指摘は 1 件まで。migration 032 |

索引:

- `uq_spec_revision_tasks_event` UNIQUE (project_id, source, source_event_id): 再送の判定。
- `idx_spec_revision_tasks_project` (project_id, status, created_at): 一覧。

## spec_revision_task_images

| 列 | 型 | 決まり |
|---|---|---|
| task_id | text NOT NULL → spec_revision_tasks(id) | |
| shot_id | text NOT NULL | 提出の `shots[].id` |
| content_type | text NOT NULL | `image/jpeg` / `image/png` / `image/webp` |
| data_base64 | text NOT NULL | 消した画像は空文字 |
| byte_length | integer NOT NULL | デコード後の大きさ (保存量の集計用) |
| deleted_at | text | 消した時刻 |

主キーは (task_id, shot_id)。画像を消しても行は残す (`data_base64 = ''`、`deleted_at` を入れる)。

保存量: 1 プロジェクトの画像 (`byte_length` の合計、消した物を除く) は 500 MiB まで。
超える提出は拒否せず、画像を保存しないで登録する。

## spec_fragments との関係

登録と同じトランザクションで `spec_fragments` に 1 行を足す (`source = 'live-review'`、`source_event_id = clientSubmissionId`)。
断片の `created_at` は既存の表の型に合わせる (SQLite は ms の整数、Postgres は timestamptz)。

migration: server/migrations/031_spec_revision_tasks.sql と 032_revision_task_layout_applied.sql (PostgreSQL)、server/src/db/spec-revision-task-sqlite.ts (ローカル SQLite。既存の DB には `SPEC_REVISION_TASK_ALTERS` で列を足す)。
Drizzle: server/src/db/schema/spec-revision-task.ts (C++ 版の表の定義を作る元。移植は別 PR)。
