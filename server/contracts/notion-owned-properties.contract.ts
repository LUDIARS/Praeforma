import type { notionPageProperties } from '../src/lib/notion-publication-content.ts';
import type { ContractOf } from './contract-types.ts';

export default {
  post: (result, _, team) =>
    Object.keys(result).every((key) => ['概要', '出典', 'タグ', 'チーム'].includes(key)) &&
    ('チーム' in result) === (team !== null),
} satisfies ContractOf<typeof notionPageProperties>;
