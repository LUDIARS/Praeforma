// @spec EG-LR-3 未送信の上限
import type { checkOutboxAdmission } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-36: admitted only when the outbox stays within 20 entries and 64 MiB including the new body. */
export default {
  post: (result, entries, newBytes) => {
    const total = entries.reduce((sum, entry) => sum + entry.bytes.byteLength, 0) + newBytes;
    const fits = entries.length + 1 <= 20 && total <= 64 * 1024 * 1024;
    return result.ok === fits ? true : `admission ${result.ok} but fits ${fits}`;
  },
} satisfies ContractOf<typeof checkOutboxAdmission>;
