// @spec live-review §7 createDomLayoutHost の transform
import type { composeTransform } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-38: the original transform stays first and unchanged; translate() is appended last. */
export default {
  post: (result, original) => {
    const base = !original || original === 'none' ? '' : original.trim();
    if (!/translate\([^)]*px, [^)]*px\)$/.test(result)) return 'translate() is not at the end';
    return result.startsWith(base) ? true : 'the original transform was changed';
  },
} satisfies ContractOf<typeof composeTransform>;
