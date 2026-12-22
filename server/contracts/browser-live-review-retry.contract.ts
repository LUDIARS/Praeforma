// @spec EG-LR-3 再送の間隔
import type { retryDelayMs } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-35: 5 s × 2^attempt, never above 1 hour. */
export default {
  post: (delay, attempt) => {
    const step = Math.max(0, Math.floor(attempt));
    const expected = Math.min(3_600_000, 5000 * 2 ** Math.min(step, 30));
    return delay === expected ? true : `expected ${expected} ms, got ${delay}`;
  },
} satisfies ContractOf<typeof retryDelayMs>;
