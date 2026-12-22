/** Live review revision tasks (spec/feature/live-review.md §2). Management events are not published. */
import { Hono } from 'hono';
import { bodyLimit } from 'hono/body-limit';
import { and, eq, isNull } from 'drizzle-orm';
import { getDb } from '../db/connection.ts';
import { projects, type ProjectRole } from '../db/schema/project.ts';
import { requireAuth, getIdentity } from '../middleware/require-auth.ts';
import { requireRole } from '../middleware/require-role.ts';
import { parsePagination } from '../lib/pagination.ts';
import { AppError } from '../lib/errors.ts';
import { recordAudit } from '../lib/audit.ts';
import {
  LIVE_REVIEW_LIMITS, REVISION_TASK_STATUSES, layoutApplyRequestSchema, revisionTaskPatchSchema, type RevisionTaskStatus,
} from '../../../shared/live-review.ts';
import { applyLayoutToScene, describeLayoutLinks } from '../lib/revision-layout-apply.ts';
import { submitRevisionTask } from '../lib/revision-task-submit.ts';
import { patchRevisionTask } from '../lib/revision-task-update.ts';
import { deleteRevisionTaskImage } from '../lib/revision-task-store.ts';
import {
  countRevisionTasks, listRevisionTaskImages, listRevisionTasks, readRevisionTask, readRevisionTaskImage, readRevisionTaskPayload,
} from '../lib/revision-task-reads.ts';

const VIEW_ROLES: readonly ProjectRole[] = ['owner', 'planner', 'designer', 'programmer', 'reviewer', 'viewer'];
const EDIT_ROLES: readonly ProjectRole[] = ['owner', 'planner', 'designer', 'programmer', 'reviewer'];
/** "シーンに反映" writes a scene, so it takes the scene save roles (routes/scene-editor.ts). */
const SCENE_EDIT_ROLES: readonly ProjectRole[] = ['owner', 'planner'];

export interface RevisionTaskRouterOptions {
  imageStorageLimitBytes?: number;
  /** True while scene writes are forwarded to the C++ server (then "シーンに反映" answers 409, §6). */
  sceneWritesForwarded?: () => boolean;
}

function parseStatus(value: string | undefined): RevisionTaskStatus | undefined {
  if (value === undefined || value === '') return undefined;
  if (!(REVISION_TASK_STATUSES as readonly string[]).includes(value)) throw AppError.badRequest('invalid_status');
  return value as RevisionTaskStatus;
}

export function makeRevisionTaskRouter(options: RevisionTaskRouterOptions = {}): Hono {
  const storageLimit = options.imageStorageLimitBytes ?? LIVE_REVIEW_LIMITS.projectImageBytes;
  const applyUnavailable = options.sceneWritesForwarded ?? (() => false);
  const router = new Hono();
  router.use('*', requireAuth, requireRole(VIEW_ROLES));
  router.use('*', async (context, next) => {
    const [project] = await getDb().select({ id: projects.id }).from(projects)
      .where(and(eq(projects.id, context.req.param('pid')!), isNull(projects.deletedAt))).limit(1);
    if (!project) throw AppError.notFound('project_not_found');
    await next();
  });
  const imageUrl = (pid: string, tid: string) => (shotId: string) =>
    `/api/projects/${encodeURIComponent(pid)}/revision-tasks/${encodeURIComponent(tid)}/images/${encodeURIComponent(shotId)}`;

  router.post('/', requireRole(EDIT_ROLES), bodyLimit({ maxSize: LIVE_REVIEW_LIMITS.bodyBytes }), async (context) => {
    const raw = new Uint8Array(await context.req.arrayBuffer());
    const result = await submitRevisionTask(context.req.param('pid')!, raw, getIdentity(context).userId, storageLimit);
    return context.json(result.body, result.status);
  });

  router.get('/', async (context) => {
    const page = parsePagination(context.req.query());
    if (!Number.isInteger(page.limit) || !Number.isInteger(page.offset)) throw AppError.badRequest('invalid_page');
    const pid = context.req.param('pid')!;
    const layoutId = context.req.query('layout_id') || undefined;
    const { items, hasMore } = await listRevisionTasks(pid, { status: parseStatus(context.req.query('status')), layoutId, ...page });
    return context.json({ items, hasMore, counts: await countRevisionTasks(pid),
      canEdit: EDIT_ROLES.includes(context.get('projectRole')), ...page });
  });

  router.get('/:tid', async (context) => {
    const pid = context.req.param('pid')!;
    const tid = context.req.param('tid')!;
    const task = await readRevisionTask(pid, tid);
    const payload = task ? await readRevisionTaskPayload(pid, tid) : null;
    if (!task || !payload) throw AppError.notFound('revision_task_not_found');
    const unavailable = applyUnavailable();
    return context.json({ task, payload, images: await listRevisionTaskImages(pid, tid, imageUrl(pid, tid)),
      canEdit: EDIT_ROLES.includes(context.get('projectRole')),
      canApplyLayout: SCENE_EDIT_ROLES.includes(context.get('projectRole')) && !unavailable,
      layoutLinks: await describeLayoutLinks(pid, task, payload, unavailable) });
  });

  router.get('/:tid/images/:shotId', async (context) => {
    const image = await readRevisionTaskImage(context.req.param('pid')!, context.req.param('tid')!, context.req.param('shotId')!);
    if (!image) throw AppError.notFound('revision_task_image_not_found');
    return new Response(new Uint8Array(image.bytes), { status: 200, headers: {
      'content-type': image.contentType,
      'content-length': String(image.bytes.length),
      'x-content-type-options': 'nosniff',
      'content-security-policy': "default-src 'none'; sandbox",
      'cache-control': 'no-store',
    } });
  });

  router.patch('/:tid', requireRole(EDIT_ROLES), bodyLimit({ maxSize: 32768 }), async (context) => {
    const parsed = revisionTaskPatchSchema.safeParse(await context.req.json().catch(() => null));
    if (!parsed.success) throw AppError.badRequest('invalid_revision_task_patch', parsed.error.flatten());
    const task = await patchRevisionTask(context.req.param('pid')!, context.req.param('tid')!, parsed.data, getIdentity(context).userId);
    return context.json({ task });
  });

  // PF-LR-6〜8: only a person's explicit request moves the scene element; the scene and the task change together.
  router.post('/:tid/annotations/:aid/apply-to-scene', requireRole(SCENE_EDIT_ROLES), bodyLimit({ maxSize: 4096 }), async (context) => {
    if (applyUnavailable()) throw AppError.conflict('revision_layout_apply_unavailable');
    const parsed = layoutApplyRequestSchema.safeParse(await context.req.json().catch(() => null));
    if (!parsed.success) throw AppError.badRequest('invalid_layout_apply', parsed.error.flatten());
    const pid = context.req.param('pid')!;
    const tid = context.req.param('tid')!;
    const aid = context.req.param('aid')!;
    const identity = getIdentity(context);
    const outcome = await applyLayoutToScene(pid, tid, aid, parsed.data, identity.userId);
    await recordAudit({ projectId: pid, actor: identity, action: 'scene.save', targetKind: 'layout', targetId: outcome.layoutId,
      meta: { revision: outcome.sceneRevision, source: 'revision-task', taskId: tid, annotationId: aid, elementId: outcome.elementId } });
    return context.json({ task: outcome.task, document: outcome.document, layoutId: outcome.layoutId, elementId: outcome.elementId });
  });

  router.delete('/:tid/images/:shotId', requireRole(EDIT_ROLES), async (context) => {
    const outcome = await deleteRevisionTaskImage(context.req.param('pid')!, context.req.param('tid')!, context.req.param('shotId')!,
      new Date().toISOString());
    if (outcome === 'missing') throw AppError.notFound('revision_task_image_not_found');
    return context.json({ deleted: true, alreadyDeleted: outcome === 'already' });
  });
  return router;
}
