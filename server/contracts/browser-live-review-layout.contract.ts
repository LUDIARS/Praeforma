// @spec EG-LR-12 配置の指摘は部品ごとに 1 件
import type { upsertLayoutAnnotation } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

const same = (a: readonly number[], b: readonly number[]) => a.every((value, index) => value === b[index]);

/** C-37: at most one layout per target.id; the first rect is kept; returning to it removes the annotation. */
export default {
  post: (result, annotations, input) => {
    const layouts = result.annotations.filter((item) => item.kind === 'layout' && item.target.id === input.target.id);
    if (layouts.length > 1) return 'two layout annotations for one part';
    const before = annotations.find((item) => item.kind === 'layout' && item.target.id === input.target.id);
    const firstRect = before && before.kind === 'layout' ? before.rect : input.rect;
    if (same(firstRect, input.toRect)) return layouts.length === 0 ? true : 'returned to the first position but kept';
    const after = layouts[0];
    if (!after || after.kind !== 'layout') return 'layout annotation missing';
    if (!same(after.rect, firstRect)) return 'first rect changed';
    return same(after.toRect, input.toRect) ? true : 'toRect not updated';
  },
} satisfies ContractOf<typeof upsertLayoutAnnotation>;
