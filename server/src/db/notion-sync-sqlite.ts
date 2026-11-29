// Local SQLite equivalent of migration 030.
export const NOTION_SYNC_DDL = [
  `CREATE TABLE IF NOT EXISTS notion_sync_settings (
  project_id TEXT PRIMARY KEY REFERENCES projects(id),
  data_source_id TEXT NOT NULL,
  team TEXT NOT NULL,
  auto_sync INTEGER NOT NULL DEFAULT 0,
  configured_by TEXT NOT NULL,
  last_status TEXT NOT NULL DEFAULT 'idle',
  last_run_at TEXT,
  retry_at TEXT,
  UNIQUE (data_source_id, team)
)`,
  `CREATE TABLE IF NOT EXISTS notion_fragment_versions (
  project_id TEXT NOT NULL REFERENCES projects(id),
  page_id TEXT NOT NULL,
  edited_at TEXT NOT NULL,
  fragment_id TEXT NOT NULL REFERENCES spec_fragments(id),
  corrects_fragment_id TEXT REFERENCES spec_fragments(id),
  PRIMARY KEY (project_id, page_id, edited_at)
)`,
  `CREATE INDEX IF NOT EXISTS idx_notion_fragment_versions_fragment ON notion_fragment_versions(project_id, fragment_id)`,
  `CREATE TABLE IF NOT EXISTS notion_sync_outbox (
  project_id TEXT NOT NULL REFERENCES projects(id),
  data_source_id TEXT NOT NULL,
  entity_kind TEXT NOT NULL CHECK (entity_kind IN ('sprint', 'spec', 'disposition')),
  entity_id TEXT NOT NULL,
  source_url TEXT,
  page_id TEXT,
  payload TEXT NOT NULL,
  delivered_payload TEXT,
  create_state TEXT NOT NULL DEFAULT 'ready' CHECK (create_state IN ('ready', 'uncertain')),
  PRIMARY KEY (project_id, data_source_id, entity_kind, entity_id)
)`,
  `CREATE INDEX IF NOT EXISTS idx_notion_outbox_page ON notion_sync_outbox(data_source_id, page_id)`,
  `CREATE TABLE IF NOT EXISTS unity_scene_specs (
  project_id TEXT NOT NULL REFERENCES projects(id),
  scene_guid TEXT NOT NULL,
  spec_id TEXT NOT NULL REFERENCES specs(id),
  scene_path TEXT NOT NULL,
  PRIMARY KEY (project_id, scene_guid, spec_id)
)`,
];
