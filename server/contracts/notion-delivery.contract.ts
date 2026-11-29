import type { planNotionCreate } from '../src/lib/notion-delivery-plan.ts';
import type { ContractOf } from './contract-types.ts';

export default {
  post: (result, uncertain, matches) => {
    const pages = new Set(matches);
    if (pages.size > 1) return result.kind === 'hold';
    if (pages.size === 1) return result.kind === 'attach' && pages.has(result.pageId);
    return result.kind === (uncertain ? 'hold' : 'create');
  },
} satisfies ContractOf<typeof planNotionCreate>;
