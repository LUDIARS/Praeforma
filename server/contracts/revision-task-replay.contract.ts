// @spec PF-LR-1 冪等
import type { decideReplay } from '../src/lib/revision-task-replay.ts';
import type { ContractOf } from './contract-types.ts';

/** C-26: a resend replays only when the raw-body digest and the author both match; anything else conflicts. */
export default {
  post: (decision, existing, digest, actor) =>
    decision === (existing.payloadSha256 === digest && existing.createdBy === actor ? 'replay' : 'conflict')
      ? true : `expected the other decision than ${decision}`,
} satisfies ContractOf<typeof decideReplay>;
