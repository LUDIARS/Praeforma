// @spec PF-LR-8 反映の記録
import type { recordLayoutApplied } from '../src/lib/revision-layout-applied.ts';
import type { ContractOf } from './contract-types.ts';

/** C-28: a second apply of the same annotation is refused (null); otherwise exactly the entry is appended. */
export default {
  post: (next, applied, entry) => {
    const again = applied.some((item) => item.annotationId === entry.annotationId);
    if (again) return next === null ? true : 'the same annotation was recorded twice';
    if (!next) return 'a first apply was refused';
    if (next.length !== applied.length + 1) return 'record did not grow by one';
    const last = next[next.length - 1]!;
    if (last.annotationId !== entry.annotationId || last.sceneRevision !== entry.sceneRevision
      || last.appliedAt !== entry.appliedAt || last.appliedBy !== entry.appliedBy) return 'appended entry differs';
    return applied.every((item, index) => next[index] === item) ? true : 'earlier entries changed';
  },
} satisfies ContractOf<typeof recordLayoutApplied>;
