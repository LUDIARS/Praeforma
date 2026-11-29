import type { classifyNotionFailure } from '../src/lib/notion-http.ts';
import type { ContractOf } from './contract-types.ts';

export default {
  post: (result, status, retryAfter, now) => {
    if (status === 429) {
      const seconds = retryAfter !== null && /^\d+$/.test(retryAfter) ? Number(retryAfter) : 1;
      return result.kind === 'rate_limited' && result.retryAt >= now + Math.max(1, seconds) * 1000;
    }
    if (status === null || status >= 500 || status === 409 || status === 408) return result.kind === 'uncertain';
    return result.kind === 'rejected';
  },
} satisfies ContractOf<typeof classifyNotionFailure>;
