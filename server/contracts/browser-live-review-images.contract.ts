// @spec live-review §7 画像の合計の上限
import type { fitImagesToBudget } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-41: kept images fit the budget, missing images stay dropped, and drops come from the back (kept ones form a prefix). */
export default {
  post: (keep, sizes, budget) => {
    if (keep.length !== sizes.length) return 'length differs';
    const total = sizes.reduce<number>((sum, size, index) => sum + (keep[index] ? size ?? 0 : 0), 0);
    if (total > budget) return 'kept images exceed the budget';
    if (sizes.some((size, index) => (size === null || size === undefined) && keep[index])) return 'a missing image was kept';
    const present = sizes.map((size, index) => index).filter((index) => sizes[index] !== null && sizes[index] !== undefined);
    const firstDropped = present.findIndex((index) => !keep[index]);
    return firstDropped < 0 || present.slice(firstDropped).every((index) => !keep[index]) ? true : 'an earlier image was dropped before a later one';
  },
} satisfies ContractOf<typeof fitImagesToBudget>;
