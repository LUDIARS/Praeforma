// @spec live-review §1 rect
import type { normalizeRect } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-31: null, or integers in 0..10000 with w > 0, h > 0, x + w ≤ 10000 and y + h ≤ 10000. */
export default {
  post: (result) => {
    if (result === null) return true;
    if (result.length !== 4 || !result.every((value) => Number.isInteger(value) && value >= 0 && value <= 10000)) return 'not 4 integers in 0..10000';
    const [x, y, w, h] = result;
    return w > 0 && h > 0 && x + w <= 10000 && y + h <= 10000 ? true : 'rect out of bounds';
  },
} satisfies ContractOf<typeof normalizeRect>;
