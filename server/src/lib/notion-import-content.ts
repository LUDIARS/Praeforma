import { notionId, plainText, type NotionBlock, type NotionBoard, type NotionPage, type NotionRichText } from './notion-board.ts';
import { NotionRequestError } from './notion-http.ts';

interface BlockText {
  rich_text?: NotionRichText[];
  caption?: NotionRichText[];
  cells?: NotionRichText[][];
  title?: string;
  expression?: string;
}

async function bodyLines(board: NotionBoard, id: string, seen: Set<string>): Promise<string[]> {
  if (seen.has(id)) throw new NotionRequestError({ kind: 'uncertain' });
  seen.add(id);
  const lines: string[] = [];
  for (const block of await board.blocks(id)) {
    const body = block[block.type] as BlockText | undefined;
    if (body?.rich_text) lines.push(plainText(body.rich_text));
    if (body?.caption) lines.push(plainText(body.caption));
    if (body?.cells) lines.push(body.cells.map(plainText).join('\t'));
    if (body?.title) lines.push(body.title);
    if (body?.expression) lines.push(body.expression);
    if (block.has_children && embeddedBody(block)) lines.push(...await bodyLines(board, notionId(block.id), seen));
  }
  seen.delete(id);
  return lines;
}

function embeddedBody(block: NotionBlock): boolean {
  // Linked and nested pages have their own ownership and version.
  return !['child_page', 'child_database', 'link_to_page', 'synced_block'].includes(block.type);
}

export async function readNotionFragmentContent(board: NotionBoard, page: NotionPage): Promise<string> {
  const title = page.properties['概要']?.title;
  if (!Array.isArray(title)) throw new NotionRequestError({ kind: 'uncertain' });
  const lines = await bodyLines(board, notionId(page.id), new Set());
  return [plainText(title), ...lines].join('\n');
}

export function isPfSource(source: string | null | undefined, publicUrl: URL): boolean {
  if (!source) return false;
  let url: URL;
  try { url = new URL(source); }
  catch { return false; }
  return url.origin === publicUrl.origin && url.pathname.startsWith('/projects/') &&
    /^(sprint|spec):.+/.test(url.searchParams.get('pfEntity') ?? '');
}
