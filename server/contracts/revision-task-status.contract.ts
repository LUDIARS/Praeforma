// @spec PF-LR-3 状態
import type { planRevisionStatus } from '../src/lib/revision-task-status.ts';
import { canTransitionRevisionTask } from '../../shared/live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-24: invalid transitions return null; resolved/rejected set resolvedAt, open clears it, no change keeps it. */
export default {
  post: (plan, current, requested, now) => {
    if (requested !== undefined && requested !== current.status && !canTransitionRevisionTask(current.status, requested)) {
      return plan === null ? true : 'invalid transition was planned';
    }
    if (!plan) return 'valid request was refused';
    if (requested === undefined || requested === current.status) return plan.status === current.status && plan.resolvedAt === current.resolvedAt ? true : 'unchanged status altered the task';
    if (plan.status !== requested) return 'planned status differs from the request';
    if (requested === 'resolved' || requested === 'rejected') return plan.resolvedAt === now ? true : 'terminal status without resolvedAt';
    if (requested === 'open') return plan.resolvedAt === null ? true : 'reopened task keeps resolvedAt';
    return plan.resolvedAt === current.resolvedAt ? true : 'in_progress changed resolvedAt';
  },
} satisfies ContractOf<typeof planRevisionStatus>;
