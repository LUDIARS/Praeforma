/** Build the stored columns of a revision task and its fragment from a validated submission (§8.1, §8.3). */
import { createHash } from 'node:crypto';
import {
  revisionTaskFragmentContent, revisionTaskTitle, type LiveReviewPayload, type LiveReviewSubmission,
} from '../../../shared/live-review.ts';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:2000feb3 */
import augurContract_2319650f from '../../contracts/revision-task-record.contract.ts'; /* augur-inject:contract-predicate:c15cbc21 */

export interface RevisionTaskRecord {
  title: string;
  appJson: string;
  /** shots without image bytes, plus annotations */
  payloadJson: string;
  annotationCount: number;
  fragmentContent: string;
  /** layoutId of the first shot as sent (not yet checked against the project) */
  firstLayoutId: string | null;
}

export function buildRevisionTaskRecord(submission: LiveReviewSubmission, taskId: string): RevisionTaskRecord {
  const payload: LiveReviewPayload = {
    shots: submission.shots.map(({ image, ...shot }) => (image ? { ...shot, image: { contentType: image.contentType } } : shot)),
    annotations: submission.annotations,
  };
  return {
    title: revisionTaskTitle(submission),
    appJson: JSON.stringify(submission.app),
    payloadJson: JSON.stringify(payload),
    annotationCount: submission.annotations.length,
    fragmentContent: revisionTaskFragmentContent(submission, taskId),
    firstLayoutId: submission.shots[0]?.scene?.layoutId ?? null,
  };
}
// @ts-expect-error augur-inject
buildRevisionTaskRecord = contract(buildRevisionTaskRecord, { ...augurContract_2319650f, contractId: 'C-25', mode: 'observe', sample: 1, where: 'server/src/lib/revision-task-record.ts:18', rule: 'contract-wrap', id: '2319650f' }); /* augur-inject:contract-wrap:2319650f */

/** PF-LR-1: SHA-256 of the raw request body bytes (not normalized). */
export function rawBodySha256(raw: Uint8Array): string {
  return createHash('sha256').update(raw).digest('hex');
}
