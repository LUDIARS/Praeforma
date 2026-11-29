import type { classifyNotionFragment } from '../src/lib/notion-fragment-input.ts';
import type { ContractOf } from './contract-types.ts';

export default {
  post: (result, page, content, previous, existing) => {
    if (page.isPf) return result.kind === 'ignore';
    if (existing !== null) return result.kind === 'reuse' && result.fragmentId === existing;
    if (!content.trim()) return result.kind === 'ignore';
    if (previous?.content === content) return result.kind === 'reuse' && result.fragmentId === previous.id;
    return result.kind === 'insert' && result.corrects === (previous?.id ?? null) &&
      result.content === content && /^notion:[a-f\d]{64}$/.test(result.eventId);
  },
} satisfies ContractOf<typeof classifyNotionFragment>;
