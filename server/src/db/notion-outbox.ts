import { versionBatch, versionRows } from './spec-version-store.ts';

export interface NotionOutboxKey {
  projectId: string;
  dataSourceId: string;
  kind: 'sprint' | 'spec' | 'disposition';
  entityId: string;
}
export interface NotionOutboxItem {
  key: NotionOutboxKey;
  payload: string;
  sourceUrl: string | null;
  pageId: string | null;
  uncertain: boolean;
  delivered: boolean;
}
export interface NotionOutboxInput {
  payload: string;
  sourceUrl?: string;
  pageId?: string;
}

const columns = 'project_id,data_source_id,entity_kind,entity_id';
const where = 'project_id=? AND data_source_id=? AND entity_kind=? AND entity_id=?';
const values = (key: NotionOutboxKey): string[] => [key.projectId, key.dataSourceId, key.kind, key.entityId];

export async function enqueueNotion(key: NotionOutboxKey, input: NotionOutboxInput): Promise<NotionOutboxItem> {
  await versionBatch([{
    sql: `INSERT INTO notion_sync_outbox(${columns},payload,source_url,page_id)
      VALUES(?,?,?,?,?,?,?) ON CONFLICT(${columns}) DO UPDATE SET payload=excluded.payload
      WHERE notion_sync_outbox.payload<>excluded.payload`,
    args: [...values(key), input.payload, input.sourceUrl ?? null, input.pageId ?? null],
  }]);
  const [row] = await versionRows(`SELECT * FROM notion_sync_outbox WHERE ${where}`, values(key));
  if (!row) throw new Error('notion_outbox_missing');
  return {
    key, payload: String(row.payload), sourceUrl: row.source_url === null ? null : String(row.source_url),
    pageId: row.page_id === null ? null : String(row.page_id), uncertain: row.create_state === 'uncertain',
    delivered: row.payload === row.delivered_payload,
  };
}

export async function setNotionCreateState(key: NotionOutboxKey, uncertain: boolean): Promise<void> {
  await versionBatch([{
    sql: `UPDATE notion_sync_outbox SET create_state=? WHERE ${where} AND create_state=?`,
    args: [uncertain ? 'uncertain' : 'ready', ...values(key), uncertain ? 'ready' : 'uncertain'], affected: 1,
  }]);
}

export async function attachNotionPage(key: NotionOutboxKey, pageId: string): Promise<void> {
  await versionBatch([{
    sql: `UPDATE notion_sync_outbox SET page_id=?,create_state='ready' WHERE ${where} AND page_id IS NULL`,
    args: [pageId, ...values(key)], affected: 1,
  }]);
}

export async function finishNotionDelivery(item: NotionOutboxItem): Promise<void> {
  await versionBatch([{
    sql: `UPDATE notion_sync_outbox SET delivered_payload=?,create_state='ready' WHERE ${where} AND payload=?`,
    args: [item.payload, ...values(item.key), item.payload], affected: 1,
  }]);
}

export async function knownNotionPages(dataSourceId: string): Promise<{ pageIds: Set<string>; sourceUrls: Set<string> }> {
  const rows = await versionRows(`SELECT page_id,source_url FROM notion_sync_outbox
    WHERE data_source_id=? AND entity_kind IN ('sprint','spec')`, [dataSourceId]);
  return {
    pageIds: new Set(rows.flatMap((row) => row.page_id == null ? [] : [String(row.page_id)])),
    sourceUrls: new Set(rows.flatMap((row) => row.source_url == null ? [] : [String(row.source_url)])),
  };
}

export async function releaseNotionCreate(key: NotionOutboxKey): Promise<void> {
  await versionBatch([{
    sql: `UPDATE notion_sync_outbox SET create_state='ready' WHERE ${where}
      AND create_state='uncertain' AND delivered_payload IS NULL AND (entity_kind='disposition' OR page_id IS NULL)`,
    args: values(key), affected: 1,
  }]);
}

export async function uncertainNotionDeliveries(pid: string, dataSourceId: string): Promise<Array<{
  kind: NotionOutboxKey['kind']; entityId: string; pageId: string | null; sourceUrl: string | null;
}>> {
  const rows = await versionRows(`SELECT entity_kind,entity_id,page_id,source_url FROM notion_sync_outbox
    WHERE project_id=? AND data_source_id=? AND create_state='uncertain' ORDER BY entity_kind,entity_id`, [pid, dataSourceId]);
  return rows.map((row) => ({
    kind: row.entity_kind as NotionOutboxKey['kind'], entityId: String(row.entity_id),
    pageId: row.page_id === null ? null : String(row.page_id),
    sourceUrl: row.source_url === null ? null : String(row.source_url),
  }));
}
