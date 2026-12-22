// @spec EG-LR-3 送信結果の分類
import type { classifySendStatus } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-34: 2xx done; 401 / 403 config; 429, 5xx and 0 (timeout / network) retry; every other status failed. */
export default {
  post: (outcome, status) => {
    const expected = status >= 200 && status < 300 ? 'done'
      : status === 401 || status === 403 ? 'config'
        : status === 429 || status >= 500 || status === 0 ? 'retry' : 'failed';
    return outcome === expected ? true : `expected ${expected} for ${status}`;
  },
} satisfies ContractOf<typeof classifySendStatus>;
