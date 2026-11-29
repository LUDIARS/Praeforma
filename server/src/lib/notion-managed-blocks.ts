import { plainText, type NotionBlock, type NotionBoard, type NotionRichText } from './notion-board.ts';
import { notionText, splitText } from './notion-publication-content.ts';

interface CodeBlock { caption?: NotionRichText[]; rich_text?: NotionRichText[] }

export async function writeNotionRequirements(board: NotionBoard, pageId: string, entityId: string, content: string): Promise<void> {
  const prefix = `Pf 仕様要件 ${entityId} · `;
  const bySlot = new Map<number, NotionBlock>();
  const surplus: string[] = [];
  const parts = splitText(content, 12000);
  for (const block of await board.blocks(pageId)) {
    if (block.type !== 'code') continue;
    const code = block.code as CodeBlock | undefined;
    const caption = plainText(code?.caption ?? []);
    if (!caption.startsWith(prefix)) continue;
    const slotText = caption.slice(prefix.length);
    if (!/^[1-9]\d*$/.test(slotText)) continue;
    const slot = Number(slotText);
    if (slot > parts.length || bySlot.has(slot)) surplus.push(block.id);
    else bySlot.set(slot, block);
  }
  const missing = [];
  for (const [index, part] of parts.entries()) {
    const slot = index + 1;
    const block = bySlot.get(slot);
    const code = { language: 'plain text', caption: notionText(prefix + slot), rich_text: notionText(part) };
    if (!block) missing.push({ type: 'code', code });
    else if (plainText((block.code as CodeBlock).rich_text ?? []) !== part) {
      await board.updateBlock(block.id, { code });
    }
  }
  // Stay below the request size limit even for multibyte text or JSON escape sequences.
  for (let start = 0; start < missing.length; start += 5) await board.append(pageId, missing.slice(start, start + 5));
  for (const id of surplus) await board.archiveBlock(id);
}
