// @spec live-review §1 件数と shotId
import type { buildSubmission } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-33: schema pf-live-review/1, 1..8 shots and 1..64 annotations, every shotId exists and every shot is used. */
export default {
  post: (body) => {
    if (body.schema !== 'pf-live-review/1') return 'wrong schema';
    if (body.shots.length < 1 || body.shots.length > 8) return 'shot count';
    if (body.annotations.length < 1 || body.annotations.length > 64) return 'annotation count';
    const shots = new Set(body.shots.map((shot) => shot.id));
    if (shots.size !== body.shots.length) return 'duplicate shot id';
    const used = new Set(body.annotations.map((item) => item.shotId));
    if (![...used].every((id) => shots.has(id))) return 'unknown shotId';
    return used.size === shots.size ? true : 'a shot without annotations was sent';
  },
} satisfies ContractOf<typeof buildSubmission>;
