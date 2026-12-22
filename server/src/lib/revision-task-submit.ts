/** PF-LR-1/2: register a `pf-live-review/1` submission as a revision task, replaying exact resends. */
import { ulid } from 'ulid';
import { AppError } from './errors.ts';
import {
  LIVE_REVIEW_SOURCE, liveReviewSubmissionSchema, type LiveReviewSubmission, type RevisionTask, type RevisionTaskWarning,
} from '../../../shared/live-review.ts';
import { decodeSubmissionImages, fitImagesToStorage } from './revision-task-images.ts';
import { buildRevisionTaskRecord, rawBodySha256 } from './revision-task-record.ts';
import { decideReplay } from './revision-task-replay.ts';
import { insertRevisionTask, REVISION_TASK_RACE } from './revision-task-store.ts';
import {
  findRevisionTaskBySubmission, layoutBelongsToProject, projectImageBytes, readRevisionTask,
} from './revision-task-reads.ts';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:eec9022c */
import augurContract_d123b081 from '../../contracts/revision-layout-submit.contract.ts'; /* augur-inject:contract-predicate:fc6732d6 */

export type SubmitResult =
  | { status: 201; body: { task: RevisionTask; replayed: false; warnings: RevisionTaskWarning[] } }
  | { status: 200; body: { task: RevisionTask; replayed: true } };

/** Parses the raw body as UTF-8 JSON and validates it. The raw bytes stay the source of the digest. */
export function parseSubmission(raw: Uint8Array): LiveReviewSubmission {
  let value: unknown;
  try {
    value = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(raw));
  } catch {
    throw AppError.badRequest('invalid_live_review', { code: 'invalid_json' });
  }
  const parsed = liveReviewSubmissionSchema.safeParse(value);
  if (!parsed.success) throw AppError.badRequest('invalid_live_review', parsed.error.flatten());
  return parsed.data;
}

async function answerResend(pid: string, eventId: string, digest: string, actor: string): Promise<SubmitResult | null> {
  const existing = await findRevisionTaskBySubmission(pid, LIVE_REVIEW_SOURCE, eventId);
  if (!existing) return null;
  if (decideReplay(existing, digest, actor) === 'conflict') throw AppError.conflict('revision_task_event_conflict');
  const task = await readRevisionTask(pid, existing.id);
  if (!task) throw AppError.conflict('revision_task_event_conflict');
  return { status: 200, body: { task, replayed: true } };
}

export async function submitRevisionTask(pid: string, raw: Uint8Array, actor: string, imageStorageLimitBytes: number): Promise<SubmitResult> {
  const submission = parseSubmission(raw);
  const images = decodeSubmissionImages(submission.shots);
  const digest = rawBodySha256(raw);
  const resend = await answerResend(pid, submission.clientSubmissionId, digest, actor);
  if (resend) return resend;

  const id = ulid();
  const record = buildRevisionTaskRecord(submission, id);
  const warnings: RevisionTaskWarning[] = [];
  let layoutId: string | null = null;
  if (record.firstLayoutId) {
    if (await layoutBelongsToProject(pid, record.firstLayoutId)) layoutId = record.firstLayoutId;
    else warnings.push('unknown_layout');
  }
  const fitted = fitImagesToStorage(images, await projectImageBytes(pid), imageStorageLimitBytes);
  if (fitted.dropped) warnings.push('images_dropped_storage_full');

  try {
    await insertRevisionTask({
      id, fragmentId: ulid(), projectId: pid, source: LIVE_REVIEW_SOURCE, sourceEventId: submission.clientSubmissionId,
      title: record.title, layoutId, appJson: record.appJson, payloadJson: record.payloadJson, payloadSha256: digest,
      annotationCount: record.annotationCount, fragmentContent: record.fragmentContent, images: fitted.images, actor, now: new Date(),
    });
  } catch (error) {
    if (!(error instanceof AppError) || error.message !== REVISION_TASK_RACE) throw error;
    // Another request registered the same submission (or its fragment) first: answer as a resend.
    const raced = await answerResend(pid, submission.clientSubmissionId, digest, actor);
    if (raced) return raced;
    throw AppError.conflict('revision_task_event_conflict');
  }
  const task = await readRevisionTask(pid, id);
  if (!task) throw AppError.internal('revision_task_missing');
  return { status: 201, body: { task, replayed: false, warnings } };
}
// @ts-expect-error augur-inject
submitRevisionTask = contract(submitRevisionTask, { ...augurContract_d123b081, contractId: 'C-29', mode: 'observe', sample: 1, where: 'server/src/lib/revision-task-submit.ts:41', rule: 'contract-wrap', id: 'd123b081' }); /* augur-inject:contract-wrap:d123b081 */
