-- Live review revision tasks (spec/schema/spec-revision-tasks.md, spec/feature/live-review.md).
-- Times are ISO 8601 strings and JSON is text so SQLite and Postgres share the same statements.
CREATE TABLE IF NOT EXISTS spec_revision_tasks (
  id text PRIMARY KEY,
  project_id text NOT NULL REFERENCES projects(id),
  source text NOT NULL,
  source_event_id text NOT NULL,
  title text NOT NULL,
  status text NOT NULL DEFAULT 'open' CHECK (status IN ('open','in_progress','resolved','rejected')),
  layout_id text REFERENCES layouts(id),
  app text NOT NULL,
  payload text NOT NULL,
  payload_sha256 text NOT NULL,
  annotation_count integer NOT NULL,
  assignee text,
  resolution_note text NOT NULL DEFAULT '',
  external_ref text,
  fragment_id text REFERENCES spec_fragments(id),
  revision integer NOT NULL DEFAULT 1,
  created_by text NOT NULL,
  created_at text NOT NULL,
  updated_by text,
  updated_at text NOT NULL,
  resolved_at text
);
CREATE UNIQUE INDEX IF NOT EXISTS uq_spec_revision_tasks_event ON spec_revision_tasks(project_id, source, source_event_id);
CREATE INDEX IF NOT EXISTS idx_spec_revision_tasks_project ON spec_revision_tasks(project_id, status, created_at);
CREATE TABLE IF NOT EXISTS spec_revision_task_images (
  task_id text NOT NULL REFERENCES spec_revision_tasks(id),
  shot_id text NOT NULL,
  content_type text NOT NULL,
  data_base64 text NOT NULL,
  byte_length integer NOT NULL,
  deleted_at text,
  PRIMARY KEY (task_id, shot_id)
);
