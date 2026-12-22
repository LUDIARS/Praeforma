/** PF-LR reads: revision task rows, counts and images, always scoped to the URL project (PF-LR-4). */
import { versionRows, parseStored } from '../db/spec-version-store.ts';
import { parseLayoutApplied } from './revision-layout-applied.ts';
import type { StoredScene } from './revision-layout-link.ts';
import type { SceneDocument } from '../../../shared/scene-editor.ts';
import {
  REVISION_TASK_STATUSES, type LiveReviewApp, type LiveReviewImageType, type LiveReviewPayload, type RevisionTask,
  type RevisionTaskCounts, type RevisionTaskImageRef, type RevisionTaskStatus,
} from '../../../shared/live-review.ts';

const TASK_COLUMNS = `t.id,t.project_id,t.source,t.source_event_id,t.title,t.status,t.layout_id,l.name AS scene_name,t.app,
  t.annotation_count,t.assignee,t.resolution_note,t.external_ref,t.fragment_id,t.revision,t.created_by,t.created_at,
  t.updated_by,t.updated_at,t.resolved_at,t.layout_applied`;
const TASK_FROM = 'FROM spec_revision_tasks t LEFT JOIN layouts l ON l.id=t.layout_id';

const nullable = (value: unknown): string | null => (value === null || value === undefined ? null : String(value));

export function toRevisionTask(row: Record<string, unknown>): RevisionTask {
  return {
    id: String(row.id), projectId: String(row.project_id), source: String(row.source), sourceEventId: String(row.source_event_id),
    title: String(row.title), status: String(row.status) as RevisionTaskStatus, layoutId: nullable(row.layout_id),
    sceneName: nullable(row.scene_name), app: parseStored<LiveReviewApp>(row.app), annotationCount: Number(row.annotation_count),
    assignee: nullable(row.assignee), resolutionNote: String(row.resolution_note ?? ''), externalRef: nullable(row.external_ref),
    fragmentId: nullable(row.fragment_id), revision: Number(row.revision), createdBy: String(row.created_by),
    createdAt: String(row.created_at), updatedBy: nullable(row.updated_by), updatedAt: String(row.updated_at),
    resolvedAt: nullable(row.resolved_at), layoutApplied: parseLayoutApplied(row.layout_applied),
  };
}

export interface RevisionTaskQuery { status?: RevisionTaskStatus; layoutId?: string; limit: number; offset: number }

/** Newest first, without payload and images. Reads one extra row to answer hasMore. */
export async function listRevisionTasks(pid: string, query: RevisionTaskQuery): Promise<{ items: RevisionTask[]; hasMore: boolean }> {
  const where = ['t.project_id=?'];
  const args: Array<string | number | null> = [pid];
  if (query.status) { where.push('t.status=?'); args.push(query.status); }
  if (query.layoutId) { where.push('t.layout_id=?'); args.push(query.layoutId); }
  const rows = await versionRows(`SELECT ${TASK_COLUMNS} ${TASK_FROM} WHERE ${where.join(' AND ')}
    ORDER BY t.created_at DESC, t.id DESC LIMIT ? OFFSET ?`, [...args, query.limit + 1, query.offset]);
  return { items: rows.slice(0, query.limit).map(toRevisionTask), hasMore: rows.length > query.limit };
}

export async function countRevisionTasks(pid: string): Promise<RevisionTaskCounts> {
  const rows = await versionRows('SELECT status, COUNT(*) AS n FROM spec_revision_tasks WHERE project_id=? GROUP BY status', [pid]);
  const counts = Object.fromEntries(REVISION_TASK_STATUSES.map((status) => [status, 0])) as RevisionTaskCounts;
  for (const row of rows) {
    const status = String(row.status) as RevisionTaskStatus;
    if (status in counts) counts[status] = Number(row.n);
  }
  return counts;
}

export async function readRevisionTask(pid: string, tid: string): Promise<RevisionTask | null> {
  const [row] = await versionRows(`SELECT ${TASK_COLUMNS} ${TASK_FROM} WHERE t.project_id=? AND t.id=?`, [pid, tid]);
  return row ? toRevisionTask(row) : null;
}

export async function readRevisionTaskPayload(pid: string, tid: string): Promise<LiveReviewPayload | null> {
  const [row] = await versionRows('SELECT payload FROM spec_revision_tasks WHERE project_id=? AND id=?', [pid, tid]);
  return row ? parseStored<LiveReviewPayload>(row.payload) : null;
}

export async function listRevisionTaskImages(pid: string, tid: string, urlOf: (shotId: string) => string): Promise<RevisionTaskImageRef[]> {
  const rows = await versionRows(`SELECT i.shot_id,i.content_type,i.byte_length,i.deleted_at FROM spec_revision_task_images i
    JOIN spec_revision_tasks t ON t.id=i.task_id WHERE t.project_id=? AND i.task_id=? ORDER BY i.shot_id`, [pid, tid]);
  return rows.map((row) => {
    const deletedAt = nullable(row.deleted_at);
    return { shotId: String(row.shot_id), contentType: String(row.content_type) as LiveReviewImageType,
      byteLength: Number(row.byte_length), deletedAt, url: deletedAt ? null : urlOf(String(row.shot_id)) };
  });
}

export interface StoredImage { contentType: LiveReviewImageType; bytes: Buffer }

/** Image bytes of a shot, or null when absent, deleted or in another project. */
export async function readRevisionTaskImage(pid: string, tid: string, shotId: string): Promise<StoredImage | null> {
  const [row] = await versionRows(`SELECT i.content_type,i.data_base64 FROM spec_revision_task_images i
    JOIN spec_revision_tasks t ON t.id=i.task_id
    WHERE t.project_id=? AND i.task_id=? AND i.shot_id=? AND i.deleted_at IS NULL`, [pid, tid, shotId]);
  if (!row) return null;
  return { contentType: String(row.content_type) as LiveReviewImageType, bytes: Buffer.from(String(row.data_base64), 'base64') };
}

/** Submission identity of an earlier registration with the same clientSubmissionId. */
export async function findRevisionTaskBySubmission(pid: string, source: string, eventId: string):
  Promise<{ id: string; payloadSha256: string; createdBy: string } | null> {
  const [row] = await versionRows(`SELECT id,payload_sha256,created_by FROM spec_revision_tasks
    WHERE project_id=? AND source=? AND source_event_id=?`, [pid, source, eventId]);
  return row ? { id: String(row.id), payloadSha256: String(row.payload_sha256), createdBy: String(row.created_by) } : null;
}

export async function layoutBelongsToProject(pid: string, layoutId: string): Promise<boolean> {
  const rows = await versionRows('SELECT id FROM layouts WHERE id=? AND project_id=? AND deleted_at IS NULL', [layoutId, pid]);
  return rows.length === 1;
}

/** Stored image bytes of the project, excluding deleted images. */
export async function projectImageBytes(pid: string): Promise<number> {
  const [row] = await versionRows(`SELECT COALESCE(SUM(i.byte_length),0) AS total FROM spec_revision_task_images i
    JOIN spec_revision_tasks t ON t.id=i.task_id WHERE t.project_id=? AND i.deleted_at IS NULL`, [pid]);
  return Number(row?.total ?? 0);
}

/** Row of scene_documents → the stored scene with the row's revision (the payload's own revision is not trusted). */
export function toStoredScene(layoutId: string, row: Record<string, unknown>): StoredScene {
  const document = parseStored<SceneDocument>(row.payload);
  const revision = Number(row.revision);
  return { layoutId, revision, document: { ...document, canvas: { ...document.canvas, revision } } };
}

/** Saved scene of a live layout of the project, or null (not saved yet, deleted, or another project's). */
export async function readStoredScene(pid: string, layoutId: string): Promise<StoredScene | null> {
  const [row] = await versionRows(`SELECT d.payload,d.revision FROM scene_documents d JOIN layouts l ON l.id=d.layout_id
    WHERE d.layout_id=? AND d.project_id=? AND l.project_id=? AND l.deleted_at IS NULL`, [layoutId, pid, pid]);
  return row ? toStoredScene(layoutId, row) : null;
}
