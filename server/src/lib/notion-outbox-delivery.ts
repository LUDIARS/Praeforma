import { attachNotionPage, finishNotionDelivery, setNotionCreateState, type NotionOutboxItem } from '../db/notion-outbox.ts';
import { NotionRequestError } from './notion-http.ts';
import { planNotionCreate } from './notion-delivery-plan.ts';
import { notionPageProperties, notionText, type NotionPublication } from './notion-publication-content.ts';
import { writeNotionRequirements } from './notion-managed-blocks.ts';
import type { NotionBoard } from './notion-board.ts';

// Persist the attempt before touching Notion. A lost response remains uncertain after restart.
async function createOnce<T>(item: NotionOutboxItem, send: () => Promise<T>): Promise<T> {
  await setNotionCreateState(item.key, true);
  try {
    return await send();
  } catch (error) {
    if (error instanceof NotionRequestError && error.failure.kind !== 'uncertain')
      await setNotionCreateState(item.key, false);
    throw error;
  }
}

export async function deliverNotionPublication(board: NotionBoard, team: string, item: NotionOutboxItem): Promise<boolean> {
  if (item.delivered) return true;
  const sourceUrl = item.sourceUrl;
  if (sourceUrl === null) throw new Error('notion_outbox_source_missing');
  const publication = { ...JSON.parse(item.payload) as NotionPublication, sourceUrl };
  let pageId = item.pageId;
  let created = false;
  if (pageId === null) {
    const decision = planNotionCreate(item.uncertain, await board.findBySource(sourceUrl));
    if (decision.kind === 'hold') return false;
    if (decision.kind === 'attach') pageId = decision.pageId;
    else {
      pageId = await createOnce(item, () => board.create(notionPageProperties(publication, team, undefined)));
      created = true;
    }
    await attachNotionPage(item.key, pageId);
  }
  if (!created) {
    const page = await board.page(pageId);
    if (page.archived || page.in_trash || page.properties['チーム']?.select?.name !== team) return false;
    if (page.parent?.type !== 'data_source_id' || page.parent.data_source_id !== item.key.dataSourceId) return false;
    await board.update(pageId, notionPageProperties(publication, null, page.properties['タグ']));
  }
  await writeNotionRequirements(board, pageId, item.key.entityId, publication.body);
  await finishNotionDelivery(item);
  return true;
}

export async function deliverNotionDisposition(board: NotionBoard, item: NotionOutboxItem): Promise<boolean> {
  if (item.delivered) return true;
  if (!item.pageId) throw new Error('notion_outbox_page_missing');
  const pageId = item.pageId;
  const marker = `Pf 処理結果 · ${item.key.entityId}\n`;
  const comments = await board.comments(pageId);
  if (!comments.some((comment) => comment.startsWith(marker))) {
    if (item.uncertain) return false;
    await createOnce(item, () => board.comment(pageId, notionText(marker + item.payload)));
  }
  await finishNotionDelivery(item);
  return true;
}
