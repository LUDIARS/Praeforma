/** PF-LR writes: register a task with its images and fragment in one transaction (PF-LR-2), update it, delete images. */
import { runDualTransaction, dialectTime, type DualStatement } from '../db/dual-dialect.ts';
import { AppError } from './errors.ts';
import type { DecodedShotImage } from './revision-task-images.ts';
import type { RevisionTaskStatus } from '../../../shared/live-review.ts';

/** Raised inside the transaction when another request registered the same submission first. */
export const REVISION_TASK_RACE = 'revision_task_event_race';

export interface RevisionTaskInsert {
  id: string;
  fragmentId: string;
  projectId: string;
  source: string;
  sourceEventId: string;
  title: string;
  layoutId: string | null;
  appJson: string;
  payloadJson: string;
  payloadSha256: string;
  annotationCount: number;
  fragmentContent: string;
  images: DecodedShotImage[];
  actor: string;
  now: Date;
}

const exactlyOne = (code: string) => (result: { changes: number }) => (result.changes === 1 ? null : AppError.conflict(code));

export async function insertRevisionTask(input: RevisionTaskInsert): Promise<void> {
  const at = input.now.toISOString();
  const statements: DualStatement[] = [{
    // spec_fragments keeps its existing time type: ms integer on SQLite, timestamptz on Postgres.
    sqlite: `INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by,created_at)
      VALUES(?,?,?,?,?,?,?) ON CONFLICT DO NOTHING`,
    args: (dialect) => [input.fragmentId, input.projectId, input.fragmentContent, input.source, input.sourceEventId, input.actor,
      dialectTime(dialect, input.now)],
    verify: exactlyOne(REVISION_TASK_RACE),
  }, {
    sqlite: `INSERT INTO spec_revision_tasks(id,project_id,source,source_event_id,title,status,layout_id,app,payload,payload_sha256,
      annotation_count,resolution_note,fragment_id,revision,created_by,created_at,updated_at)
      VALUES(?,?,?,?,?,'open',?,?,?,?,?,'',?,1,?,?,?) ON CONFLICT DO NOTHING`,
    args: () => [input.id, input.projectId, input.source, input.sourceEventId, input.title, input.layoutId, input.appJson,
      input.payloadJson, input.payloadSha256, input.annotationCount, input.fragmentId, input.actor, at, at],
    verify: exactlyOne(REVISION_TASK_RACE),
  }, ...input.images.map((image): DualStatement => ({
    sqlite: 'INSERT INTO spec_revision_task_images(task_id,shot_id,content_type,data_base64,byte_length) VALUES(?,?,?,?,?)',
    args: () => [input.id, image.shotId, image.contentType, image.dataBase64, image.byteLength],
    verify: exactlyOne('revision_task_image_conflict'),
  }))];
  await runDualTransaction(statements);
}

export interface RevisionTaskUpdate {
  status: RevisionTaskStatus;
  resolvedAt: string | null;
  assignee: string | null;
  resolutionNote: string;
  externalRef: string | null;
}

/** Revision-checked update. Returns false when the revision no longer matches. */
export async function updateRevisionTask(pid: string, tid: string, expectedRevision: number, fields: RevisionTaskUpdate,
  actor: string, now: string): Promise<boolean> {
  const [result] = await runDualTransaction([{
    sqlite: `UPDATE spec_revision_tasks SET status=?,resolved_at=?,assignee=?,resolution_note=?,external_ref=?,
      revision=revision+1,updated_by=?,updated_at=? WHERE project_id=? AND id=? AND revision=?`,
    args: () => [fields.status, fields.resolvedAt, fields.assignee, fields.resolutionNote, fields.externalRef, actor, now,
      pid, tid, expectedRevision],
  }]);
  return result?.changes === 1;
}

/** Clears the image bytes but keeps the row. Returns 'missing' when the image is absent or in another project. */
export async function deleteRevisionTaskImage(pid: string, tid: string, shotId: string, now: string): Promise<'deleted' | 'already' | 'missing'> {
  const [cleared, present] = await runDualTransaction([{
    sqlite: `UPDATE spec_revision_task_images SET data_base64='',deleted_at=? WHERE task_id=? AND shot_id=? AND deleted_at IS NULL
      AND EXISTS(SELECT 1 FROM spec_revision_tasks t WHERE t.id=? AND t.project_id=?)`,
    args: () => [now, tid, shotId, tid, pid],
  }, {
    sqlite: `SELECT i.shot_id FROM spec_revision_task_images i JOIN spec_revision_tasks t ON t.id=i.task_id
      WHERE t.project_id=? AND i.task_id=? AND i.shot_id=?`,
    args: () => [pid, tid, shotId],
  }]);
  if (cleared?.changes === 1) return 'deleted';
  return present?.rows.length ? 'already' : 'missing';
}
