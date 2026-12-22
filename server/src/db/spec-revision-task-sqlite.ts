/** PF-LR: local SQLite mirror of migrations 031 and 032 (spec/schema/spec-revision-tasks.md). */
export const SPEC_REVISION_TASK_DDL = [
  `CREATE TABLE IF NOT EXISTS spec_revision_tasks(id TEXT PRIMARY KEY, project_id TEXT NOT NULL REFERENCES projects(id), source TEXT NOT NULL, source_event_id TEXT NOT NULL, title TEXT NOT NULL, status TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open','in_progress','resolved','rejected')), layout_id TEXT REFERENCES layouts(id), app TEXT NOT NULL, payload TEXT NOT NULL, payload_sha256 TEXT NOT NULL, annotation_count INTEGER NOT NULL, assignee TEXT, resolution_note TEXT NOT NULL DEFAULT '', external_ref TEXT, fragment_id TEXT REFERENCES spec_fragments(id), revision INTEGER NOT NULL DEFAULT 1, created_by TEXT NOT NULL, created_at TEXT NOT NULL, updated_by TEXT, updated_at TEXT NOT NULL, resolved_at TEXT, layout_applied TEXT NOT NULL DEFAULT '[]')`,
  `CREATE UNIQUE INDEX IF NOT EXISTS uq_spec_revision_tasks_event ON spec_revision_tasks(project_id, source, source_event_id)`,
  `CREATE INDEX IF NOT EXISTS idx_spec_revision_tasks_project ON spec_revision_tasks(project_id, status, created_at)`,
  `CREATE TABLE IF NOT EXISTS spec_revision_task_images(task_id TEXT NOT NULL REFERENCES spec_revision_tasks(id), shot_id TEXT NOT NULL, content_type TEXT NOT NULL, data_base64 TEXT NOT NULL, byte_length INTEGER NOT NULL, deleted_at TEXT, PRIMARY KEY (task_id, shot_id))`,
];

/** Columns added after 031 to an existing local DB (migration 032). */
export const SPEC_REVISION_TASK_ALTERS = [
  `ALTER TABLE spec_revision_tasks ADD COLUMN layout_applied TEXT NOT NULL DEFAULT '[]'`,
];
