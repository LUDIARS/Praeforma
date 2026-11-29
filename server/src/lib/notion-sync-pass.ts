import { importNotionFragment, notionFragmentDispositions, observedNotionVersion } from '../db/notion-fragments.ts';
import { enqueueNotion, knownNotionPages, type NotionOutboxKey } from '../db/notion-outbox.ts';
import type { NotionSyncSettings } from '../db/notion-sync-settings.ts';
import { listSprints } from './spec-sprint-store.ts';
import { publishManagementChange } from './management-events.ts';
import { isPfSource, readNotionFragmentContent } from './notion-import-content.ts';
import { notionId, type NotionBoard } from './notion-board.ts';
import { NotionRequestError } from './notion-http.ts';
import { deliverNotionDisposition, deliverNotionPublication } from './notion-outbox-delivery.ts';
import { specPublication, sprintPublication, type NotionPublication } from './notion-publication-content.ts';
import { readPlanningRequirements } from './planning-requirements.ts';

export interface NotionSyncResult {
  imported: number;
  published: number;
  reported: number;
  held: number;
  rejectedStatus: number | null;
}

export async function syncNotionBoard(
  board: NotionBoard, base: URL, settings: NotionSyncSettings, actor: string,
): Promise<NotionSyncResult> {
  const { projectId, dataSourceId, team } = settings;
  const result: NotionSyncResult = { imported: 0, published: 0, reported: 0, held: 0, rejectedStatus: null };
  const pages = await board.teamPages(team);
  const known = await knownNotionPages(dataSourceId);
  const incoming = new Set<string>();
  const isPublishedPage = (id: string, source: string | null | undefined) =>
    isPfSource(source, base) || known.pageIds.has(id) || (source != null && known.sourceUrls.has(source));
  for (const page of pages) {
    const id = notionId(page.id);
    if (isPublishedPage(id, page.properties['出典']?.url)) continue;
    const edited = Date.parse(page.last_edited_time);
    if (!Number.isFinite(edited)) throw new NotionRequestError({ kind: 'uncertain' });
    const version = { id, editedAt: new Date(edited).toISOString(), isPf: false };
    if (await observedNotionVersion(projectId, version)) {
      incoming.add(id);
      continue;
    }
    const content = await readNotionFragmentContent(board, page);
    const latest = await board.page(id);
    // A block may have changed between reading the card and its body. Retry on the next pass.
    if (Date.parse(latest.last_edited_time) !== edited || latest.in_trash || latest.archived ||
        latest.properties['チーム']?.select?.name !== team || isPublishedPage(id, latest.properties['出典']?.url)) continue;
    incoming.add(id);
    const imported = await importNotionFragment(projectId, actor, version, content);
    if (!imported?.inserted) continue;
    result.imported++;
    publishManagementChange({
      entity: 'spec', operation: 'created', projectId, targetId: imported.fragmentId,
      changeId: 'fragment:created', observedAt: new Date().toISOString(),
    });
  }

  const key = (kind: NotionOutboxKey['kind'], entityId: string): NotionOutboxKey =>
    ({ projectId, dataSourceId, kind, entityId });
  const deliver = async (count: 'reported' | 'published', operation: () => Promise<boolean>) => {
    try {
      if (await operation()) result[count]++;
      else result.held++;
    } catch (error) {
      if (!(error instanceof NotionRequestError) || error.failure.kind !== 'rejected') throw error;
      result.rejectedStatus ??= error.failure.status;
    }
  };
  const publish = async (kind: 'sprint' | 'spec', id: string, publication: NotionPublication) => {
    const item = await enqueueNotion(key(kind, id), { payload: JSON.stringify(publication), sourceUrl: publication.sourceUrl });
    if (!item.delivered) await deliver('published', () => deliverNotionPublication(board, team, item));
  };

  for (const disposition of await notionFragmentDispositions(projectId)) {
    if (!incoming.has(disposition.pageId)) continue;
    const label = disposition.state === 'integrated' ? '統合' : '棄却';
    const payload = [`Pf 仕様版 ${disposition.version} · ${label}`, disposition.reason].filter(Boolean).join('\n');
    const item = await enqueueNotion(key('disposition', disposition.fragmentId), { payload, pageId: disposition.pageId });
    if (!item.delivered) await deliver('reported', () => deliverNotionDisposition(board, item));
  }
  for (const spec of await readPlanningRequirements(projectId)) {
    await publish('spec', spec.id, specPublication(base, projectId, spec));
  }
  const pageSize = 100;
  for (let offset = 0; ; offset += pageSize) {
    const sprints = await listSprints(projectId, pageSize, offset);
    for (const sprint of sprints) await publish('sprint', sprint.id, sprintPublication(base, sprint));
    if (sprints.length < pageSize) return result;
  }
}
