// @spec live-review §8.5 / §17 Ergo C bridge (ergo_lr_layout_apply → {"unit","x","y","w","h"})
import type { layoutResultFromBridge } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-44: the bridge's {unit,x,y,w,h} becomes {unit, rect:[x,y,w,h]} in that order; a non-numeric value yields null. */
export default {
  post: (result, json) => {
    const source = json as { x?: unknown; y?: unknown; w?: unknown; h?: unknown } | null;
    const values = source && typeof source === 'object' ? [source.x, source.y, source.w, source.h].map(Number) : [];
    const valid = values.length === 4 && values.every(Number.isFinite);
    if (!valid) return result === null ? true : 'invalid layout JSON accepted';
    if (!result) return 'valid layout JSON refused';
    if (result.unit.length > 32) return 'unit longer than 32';
    return result.rect.every((value, index) => value === values[index]) ? true : 'rect not [x, y, w, h]';
  },
} satisfies ContractOf<typeof layoutResultFromBridge>;
