/** PF-LR-3: plan a revision task status change. */
import { canTransitionRevisionTask, type RevisionTaskStatus } from '../../../shared/live-review.ts';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:3ce398d2 */
import augurContract_e3694768 from '../../contracts/revision-task-status.contract.ts'; /* augur-inject:contract-predicate:0a8dd878 */

export interface RevisionStatusState { status: RevisionTaskStatus; resolvedAt: string | null }

/**
 * Returns the next status and resolvedAt, or null when the transition is not allowed.
 * Requesting the current status is not a transition and keeps the task as it is.
 */
export function planRevisionStatus(current: RevisionStatusState, requested: RevisionTaskStatus | undefined, now: string):
  RevisionStatusState | null {
  if (requested === undefined || requested === current.status) return { status: current.status, resolvedAt: current.resolvedAt };
  if (!canTransitionRevisionTask(current.status, requested)) return null;
  if (requested === 'resolved' || requested === 'rejected') return { status: requested, resolvedAt: now };
  if (requested === 'open') return { status: requested, resolvedAt: null };
  return { status: requested, resolvedAt: current.resolvedAt };
}
// @ts-expect-error augur-inject
planRevisionStatus = contract(planRevisionStatus, { ...augurContract_e3694768, contractId: 'C-24', mode: 'observe', sample: 1, where: 'server/src/lib/revision-task-status.ts:10', rule: 'contract-wrap', id: 'e3694768' }); /* augur-inject:contract-wrap:e3694768 */
