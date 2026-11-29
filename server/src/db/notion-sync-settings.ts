import { AppError } from '../lib/errors.ts';
import type { NotionSettingsInput } from '../lib/notion-board.ts';
import { versionBatch, versionRows } from './spec-version-store.ts';

export interface NotionSyncSettings extends NotionSettingsInput {
  projectId: string;
  actorId: string;
  lastStatus: string;
  lastRunAt: string | null;
  retryAt: string | null;
}

function settings(row: Record<string, unknown>): NotionSyncSettings {
  return {
    projectId: String(row.project_id), dataSourceId: String(row.data_source_id), team: String(row.team),
    autoSync: Number(row.auto_sync) === 1, actorId: String(row.configured_by), lastStatus: String(row.last_status),
    lastRunAt: row.last_run_at == null ? null : String(row.last_run_at),
    retryAt: row.retry_at == null ? null : String(row.retry_at),
  };
}

export async function readNotionSettings(pid: string): Promise<NotionSyncSettings | null> {
  const [row] = await versionRows('SELECT * FROM notion_sync_settings WHERE project_id=?', [pid]);
  return row ? settings(row) : null;
}

export async function writeNotionSettings(pid: string, actor: string, input: NotionSettingsInput): Promise<void> {
  try {
    await versionBatch([{
      sql: `INSERT INTO notion_sync_settings(project_id,data_source_id,team,auto_sync,configured_by)
        VALUES(?,?,?,?,?) ON CONFLICT(project_id) DO UPDATE SET data_source_id=excluded.data_source_id,
        team=excluded.team,auto_sync=excluded.auto_sync,configured_by=excluded.configured_by`,
      args: [pid, input.dataSourceId, input.team, Number(input.autoSync), actor], affected: 1,
    }]);
  } catch (error) {
    const code = (error as { code?: string }).code;
    if (code === '23505' || code === 'SQLITE_CONSTRAINT_UNIQUE')
      throw AppError.conflict('notion_board_team_in_use');
    throw error;
  }
}

export async function automaticNotionSettings(): Promise<NotionSyncSettings[]> {
  const rows = await versionRows(`SELECT s.* FROM notion_sync_settings s JOIN projects p ON p.id=s.project_id
    JOIN project_members m ON m.project_id=s.project_id AND m.user_id=s.configured_by
    WHERE s.auto_sync=1 AND p.deleted_at IS NULL AND m.role IN ('owner','planner')
    ORDER BY s.last_run_at, s.project_id`);
  return rows.map(settings);
}

export async function canSyncNotion(pid: string, actorId: string): Promise<boolean> {
  const [row] = await versionRows(`SELECT m.user_id FROM project_members m JOIN projects p ON p.id=m.project_id
    WHERE m.project_id=? AND m.user_id=? AND m.role IN ('owner','planner') AND p.deleted_at IS NULL`, [pid, actorId]);
  return !!row;
}

export async function saveNotionRun(pid: string, status: string, retryAt: string | null): Promise<void> {
  await versionBatch([{
    sql: 'UPDATE notion_sync_settings SET last_status=?,last_run_at=?,retry_at=? WHERE project_id=?',
    args: [status, new Date().toISOString(), retryAt, pid], affected: 1,
  }]);
}
