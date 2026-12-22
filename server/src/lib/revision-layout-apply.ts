/**
 * Live review "シーンに反映" (spec/feature/live-review.md §6, PF-LR-6〜8): move the linked Pf scene element to a
 * layout annotation's `toRect`. Locking the task, reading and writing the scene and recording `layout_applied`
 * run in one transaction (runDualSteps); any refusal leaves both the scene and the task unchanged.
 */
import { runDualSteps, type DualStatement, type DualSteps } from '../db/dual-dialect.ts';
import { persistSceneStatement } from '../db/scene-persistence.ts';
import { AppError } from './errors.ts';
import type {
  LayoutApplyRequest, LayoutLink, LiveReviewLayoutAnnotation, LiveReviewPayload, LiveReviewPayloadShot, RevisionTask,
} from '../../../shared/live-review.ts';
import type { SceneDocument } from '../../../shared/scene-editor.ts';
import { assertSceneLayerReferences } from './scene-layer-references.ts';
import { findLayoutLink, planLayoutApply, type StoredScene } from './revision-layout-link.ts';
import { parseLayoutApplied, recordLayoutApplied } from './revision-layout-applied.ts';
import { readRevisionTask, readRevisionTaskPayload, readStoredScene, toStoredScene } from './revision-task-reads.ts';

export interface LayoutApplyOutcome {
  task: RevisionTask;
  document: SceneDocument;
  layoutId: string;
  elementId: string;
  sceneRevision: number;
}

/** The layout annotation `aid` of the payload and its shot; 404 / 400 when absent or of another kind. */
export function findLayoutAnnotation(payload: LiveReviewPayload, aid: string):
  { item: LiveReviewLayoutAnnotation; shot: LiveReviewPayloadShot } {
  const item = payload.annotations.find((candidate) => candidate.id === aid);
  if (!item) throw AppError.notFound('revision_annotation_not_found');
  if (item.kind !== 'layout') throw AppError.badRequest('revision_annotation_not_layout');
  const shot = payload.shots.find((candidate) => candidate.id === item.shotId);
  if (!shot) throw AppError.notFound('revision_annotation_not_found');
  return { item, shot };
}

const lockTask = (pid: string, tid: string): DualStatement => ({
  sqlite: 'SELECT revision,layout_applied FROM spec_revision_tasks WHERE project_id=? AND id=?',
  pg: 'SELECT revision,layout_applied FROM spec_revision_tasks WHERE project_id=$1 AND id=$2 FOR UPDATE',
  args: () => [pid, tid],
});

const lockScene = (pid: string, layoutId: string): DualStatement => ({
  sqlite: `SELECT d.payload,d.revision FROM scene_documents d JOIN layouts l ON l.id=d.layout_id
    WHERE d.layout_id=? AND d.project_id=? AND l.project_id=? AND l.deleted_at IS NULL`,
  pg: `SELECT d.payload,d.revision FROM scene_documents d JOIN layouts l ON l.id=d.layout_id
    WHERE d.layout_id=$1 AND d.project_id=$2 AND l.project_id=$3 AND l.deleted_at IS NULL FOR UPDATE OF d`,
  args: () => [layoutId, pid, pid],
});

const blocked = (reason: string) => AppError.conflict(reason);

/**
 * (1) lock the task, check expectedRevision and that the annotation is not applied yet → (2) read the scene, check
 * expectedSceneRevision and the link, check the moved document with sceneSaveSchema → (3) write the scene through
 * the scene save compare-and-swap → (4) record layout_applied. One transaction.
 *
 * Layer references are checked on a read before the transaction (assertSceneLayerReferences is async): a move does
 * not change layers, and the in-transaction revision check guarantees the same document is written.
 */
export async function applyLayoutToScene(pid: string, tid: string, aid: string, request: LayoutApplyRequest, actor: string):
  Promise<LayoutApplyOutcome> {
  const payload = await readRevisionTaskPayload(pid, tid);
  if (!payload) throw AppError.notFound('revision_task_not_found');
  const { item, shot } = findLayoutAnnotation(payload, aid);
  const layoutId = shot.scene?.layoutId;
  if (!layoutId) throw blocked('revision_layout_not_linked');
  const before = await readStoredScene(pid, layoutId);
  if (before && before.revision === request.expectedSceneRevision) {
    await assertSceneLayerReferences(pid, layoutId, before.document.layers ?? []);
  }

  const now = new Date();
  const applied = await runDualSteps(function* steps(): DualSteps<{ document: SceneDocument; elementId: string; sceneRevision: number }> {
    const taskRows = (yield lockTask(pid, tid)).rows;
    const taskRow = taskRows[0];
    if (!taskRow) throw AppError.notFound('revision_task_not_found');
    if (Number(taskRow.revision) !== request.expectedRevision) throw AppError.conflict('revision_task_revision_conflict');
    const record = parseLayoutApplied(taskRow.layout_applied);
    if (record.some((entry) => entry.annotationId === aid)) throw blocked('revision_layout_already_applied');

    const sceneRow = (yield lockScene(pid, layoutId)).rows[0];
    const scene: StoredScene | null = sceneRow ? toStoredScene(layoutId, sceneRow) : null;
    if (scene && scene.revision !== request.expectedSceneRevision) throw AppError.conflict('scene_revision_conflict');
    const plan = planLayoutApply(shot, item, scene);
    if (!plan.ok) {
      if (plan.reason === 'invalid_scene') throw AppError.badRequest('invalid_scene', plan.detail);
      throw blocked(plan.reason);
    }

    yield persistSceneStatement(layoutId, pid, plan.document, request.expectedSceneRevision, now);
    const sceneRevision = request.expectedSceneRevision + 1;
    const next = recordLayoutApplied(record, { annotationId: aid, sceneRevision, appliedAt: now.toISOString(), appliedBy: actor });
    if (!next) throw blocked('revision_layout_already_applied');
    yield {
      sqlite: `UPDATE spec_revision_tasks SET layout_applied=?,revision=revision+1,updated_by=?,updated_at=?
        WHERE project_id=? AND id=? AND revision=?`,
      args: () => [JSON.stringify(next), actor, now.toISOString(), pid, tid, request.expectedRevision],
      verify: (result) => (result.changes === 1 ? null : AppError.conflict('revision_task_revision_conflict')),
    } satisfies DualStatement;
    return { document: plan.document, elementId: plan.elementId, sceneRevision };
  });

  const task = await readRevisionTask(pid, tid);
  if (!task) throw AppError.notFound('revision_task_not_found');
  return { task, layoutId, ...applied };
}

/**
 * Link of every layout annotation, for the detail screen: the apply button is shown only for linked ones and the
 * reason is shown otherwise (§17.5). Scenes are read once per layout.
 */
export async function describeLayoutLinks(pid: string, task: RevisionTask, payload: LiveReviewPayload, applyUnavailable: boolean):
  Promise<Record<string, LayoutLink>> {
  const links: Record<string, LayoutLink> = {};
  const scenes = new Map<string, StoredScene | null>();
  const applied = new Set(task.layoutApplied.map((entry) => entry.annotationId));
  for (const item of payload.annotations) {
    if (item.kind !== 'layout') continue;
    if (applied.has(item.id)) { links[item.id] = { linked: false, reason: 'revision_layout_already_applied' }; continue; }
    if (applyUnavailable) { links[item.id] = { linked: false, reason: 'revision_layout_apply_unavailable' }; continue; }
    const shot = payload.shots.find((candidate) => candidate.id === item.shotId);
    const layoutId = shot?.scene?.layoutId;
    if (!shot || !layoutId) { links[item.id] = { linked: false, reason: 'revision_layout_not_linked' }; continue; }
    if (!scenes.has(layoutId)) scenes.set(layoutId, await readStoredScene(pid, layoutId));
    const scene = scenes.get(layoutId) ?? null;
    const link = findLayoutLink(shot, item, scene);
    links[item.id] = link.ok && scene
      ? { linked: true, layoutId, frameId: link.frame.id, elementId: link.element.id, sceneRevision: scene.revision }
      : { linked: false, reason: link.ok ? 'revision_layout_not_linked' : link.reason };
  }
  return links;
}
