// @spec live-review §8.5 Ergo C bridge (ergo/live_review/c_bridge.h: JSON into the caller's buffer)
import type { bridgeJsonStep } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-42: read only when length + 1 (the NUL) fits; grow to exactly length + 1; nothing for <= 0. */
export default {
  post: (step, length, capacity) => {
    if (!(length > 0)) return step.action === 'none' ? true : 'no answer must read nothing';
    if (length + 1 <= capacity) return step.action === 'read' && step.length === length ? true : 'fitting JSON not read';
    if (step.action === 'read') return 'read a JSON that does not fit with its NUL';
    if (step.action === 'grow') return step.capacity === length + 1 ? true : 'grow must ask for length + 1 bytes';
    return true;
  },
} satisfies ContractOf<typeof bridgeJsonStep>;
