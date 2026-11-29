import { ulid } from 'ulid';
import { getLocalSqlite } from './connection.ts';
import { versionBatch, versionRows, type VersionStatement } from './spec-version-store.ts';
import { classifyNotionFragment } from '../lib/notion-fragment-input.ts';

interface NotionVersion {
  id: string;
  editedAt: string;
  isPf: boolean;
}

export async function observedNotionVersion(pid: string, page: NotionVersion): Promise<string | null> {
  const [row] = await versionRows(
    'SELECT fragment_id FROM notion_fragment_versions WHERE project_id=? AND page_id=? AND edited_at=?',
    [pid, page.id, page.editedAt],
  );
  return row ? String(row.fragment_id) : null;
}

export async function importNotionFragment(pid: string, actor: string, page: NotionVersion, content: string):
  Promise<{ fragmentId: string; inserted: boolean } | null> {
  const existing = await observedNotionVersion(pid, page);
  const [latest] = await versionRows(`SELECT f.id,f.content,v.edited_at FROM notion_fragment_versions v
    JOIN spec_fragments f ON f.id=v.fragment_id AND f.project_id=v.project_id
    WHERE v.project_id=? AND v.page_id=? ORDER BY v.edited_at DESC LIMIT 1`, [pid, page.id]);
  const previous = latest ? { id: String(latest.id), content: String(latest.content) } : null;
  const decision = classifyNotionFragment(page, content, previous, existing);
  if (decision.kind === 'ignore') return null;
  if (existing) return { fragmentId: existing, inserted: false };
  if (latest && String(latest.edited_at) > page.editedAt)
    return { fragmentId: String(latest.id), inserted: false };
  const inserted = decision.kind === 'insert';
  const fragmentId = decision.kind === 'insert' ? ulid() : decision.fragmentId;
  const steps: VersionStatement[] = [];
  if (decision.kind === 'insert') {
    steps.push({
      sql: `INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by,created_at)
        VALUES(?,?,?,'notion',?,?,?)`,
      args: [fragmentId, pid, decision.content, decision.eventId, actor, getLocalSqlite() ? Date.now() : new Date().toISOString()],
      affected: 1,
    });
  }
  steps.push({
    sql: `INSERT INTO notion_fragment_versions(project_id,page_id,edited_at,fragment_id,corrects_fragment_id)
      VALUES(?,?,?,?,?)`,
    args: [pid, page.id, page.editedAt, fragmentId, decision.kind === 'insert' ? decision.corrects : null],
    affected: 1,
  });
  await versionBatch(steps);
  return { fragmentId, inserted };
}

export async function notionFragmentDispositions(pid: string): Promise<Array<{
  fragmentId: string; pageId: string; state: 'integrated' | 'rejected'; reason: string | null; version: string;
}>> {
  const rows = await versionRows(`SELECT DISTINCT v.fragment_id,v.page_id,r.disposition,r.reason,s.confirmed_version
    FROM notion_fragment_versions v JOIN spec_reconstruction_fragments r ON r.fragment_id=v.fragment_id
    JOIN spec_reconstructions s ON s.id=r.reconstruction_id AND s.project_id=v.project_id
    WHERE v.project_id=? AND s.confirmed_version IS NOT NULL ORDER BY v.fragment_id`, [pid]);
  return rows.map((row) => ({
    fragmentId: String(row.fragment_id), pageId: String(row.page_id), state: row.disposition === 'rejected' ? 'rejected' : 'integrated',
    reason: row.reason == null ? null : String(row.reason), version: String(row.confirmed_version),
  }));
}
