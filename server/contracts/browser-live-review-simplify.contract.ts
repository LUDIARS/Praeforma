// @spec live-review §7 線の簡約
import type { simplifyStroke } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-30: the result keeps both ends, is a subsequence of the input points and is never longer. */
export default {
  post: (result, points) => {
    const count = Math.floor(points.length / 2);
    if (result.length % 2 !== 0) return 'odd length';
    if (count === 0) return result.length === 0 ? true : 'points appeared from nothing';
    if (result.length > count * 2) return 'longer than the input';
    if (result[0] !== points[0] || result[1] !== points[1]) return 'first point lost';
    if (count >= 2 && (result[result.length - 2] !== points[count * 2 - 2] || result[result.length - 1] !== points[count * 2 - 1])) return 'last point lost';
    let cursor = 0;
    for (let index = 0; index < result.length; index += 2) {
      while (cursor < count && (points[cursor * 2] !== result[index] || points[cursor * 2 + 1] !== result[index + 1])) cursor += 1;
      if (cursor >= count) return 'not a subsequence of the input';
      cursor += 1;
    }
    return true;
  },
} satisfies ContractOf<typeof simplifyStroke>;
