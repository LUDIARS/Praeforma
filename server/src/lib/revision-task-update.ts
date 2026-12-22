/** PF-LR-3: revision-checked change of status, assignee, resolution note and external reference. */
import { AppError } from './errors.ts';
import type { RevisionTask, RevisionTaskPatch } from '../../../shared/live-review.ts';
import { planRevisionStatus } from './revision-task-status.ts';
import { readRevisionTask } from './revision-task-reads.ts';
import { updateRevisionTask } from './revision-task-store.ts';

const blankToNull = (value: string | null | undefined, current: string | null): string | null =>
  value === undefined ? current : value === null || value.trim() === '' ? null : value.trim();

export async function patchRevisionTask(pid: string, tid: string, patch: RevisionTaskPatch, actor: string): Promise<RevisionTask> {
  const current = await readRevisionTask(pid, tid);
  if (!current) throw AppError.notFound('revision_task_not_found');
  if (current.revision !== patch.expectedRevision) throw AppError.conflict('revision_task_revision_conflict');
  const now = new Date().toISOString();
  const plan = planRevisionStatus({ status: current.status, resolvedAt: current.resolvedAt }, patch.status, now);
  if (!plan) throw AppError.conflict('revision_task_invalid_transition', { from: current.status, to: patch.status });
  const updated = await updateRevisionTask(pid, tid, patch.expectedRevision, {
    status: plan.status,
    resolvedAt: plan.resolvedAt,
    assignee: blankToNull(patch.assignee, current.assignee),
    resolutionNote: patch.resolutionNote ?? current.resolutionNote,
    externalRef: blankToNull(patch.externalRef, current.externalRef),
  }, actor, now);
  // Another request moved the task between the read and the update.
  if (!updated) throw AppError.conflict('revision_task_revision_conflict');
  const task = await readRevisionTask(pid, tid);
  if (!task) throw AppError.notFound('revision_task_not_found');
  return task;
}
