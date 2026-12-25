// /api/projects/:pid/feedback — シーン上のオブジェクトに対する FB / 仕様コメント。
// Melpomene 互換 (scene_path + world_position + screen_position 持ち)。
//
// v0.1 最小実装: list (filter by layout/object) + create + state 変更 + comments。

import { Hono } from 'hono';
import { and, asc, desc, eq } from 'drizzle-orm';
import { ulid } from 'ulid';
import { z } from 'zod';
import { getDb, getDbState } from '../db/connection.ts';
import { objectFeedback, feedbackComments } from '../db/schema/feedback.ts';
import { layouts, layoutObjects } from '../db/schema/layout.ts';
import { objects } from '../db/schema/object.ts';
import { type ProjectRole } from '../db/schema/project.ts';
import { requireAuth, getIdentity } from '../middleware/require-auth.ts';
import { requireRole } from '../middleware/require-role.ts';
import { AppError } from '../lib/errors.ts';
import { parsePagination } from '../lib/pagination.ts';

// 役割は spec/data/schema/feedback.md の「権限」
const WRITE_ROLES: readonly ProjectRole[] = ['owner', 'planner', 'designer', 'programmer', 'reviewer'];
const ALL_ROLES: readonly ProjectRole[] = [...WRITE_ROLES, 'viewer'];

const positionSchema = z.array(z.number()).length(3);
const screenSchema = z.array(z.number()).length(2);

const createSchema = z.object({
  layout_id: z.string().nullish(),
  object_id: z.string().nullish(),
  layout_object_id: z.string().nullish(),
  scene_path: z.string().nullish(),
  world_position: positionSchema.nullish(),
  screen_position: screenSchema.nullish(),
  title: z.string().min(1).max(200),
  body: z.string().max(20000).nullish(),
  priority: z.enum(['low', 'medium', 'high', 'critical']).optional(),
  category: z
    .enum(['bug', 'feature', 'improvement', 'question', 'spec-clarification'])
    .optional(),
  labels: z.array(z.string()).optional(),
});

const updateSchema = z.object({
  title: z.string().min(1).max(200).optional(),
  body: z.string().max(20000).nullish(),
  priority: z.enum(['low', 'medium', 'high', 'critical']).optional(),
  category: z
    .enum(['bug', 'feature', 'improvement', 'question', 'spec-clarification'])
    .optional(),
  state: z.enum(['open', 'in-progress', 'resolved', 'wont-fix']).optional(),
  labels: z.array(z.string()).optional(),
  assignee_user_id: z.string().nullish(),
});

const commentSchema = z.object({
  body: z.string().min(1).max(20000),
});

/** pid の指摘。 別 project の物は無いものとして 404 にする。 */
async function requireFeedback(pid: string, fid: string) {
  const [row] = await getDb()
    .select()
    .from(objectFeedback)
    .where(and(eq(objectFeedback.id, fid), eq(objectFeedback.projectId, pid)))
    .limit(1);
  if (!row) throw AppError.notFound();
  return row;
}

/** 指す先 (画面・物・配置) が同じ project にあるか。 */
async function requireTargets(pid: string, data: z.infer<typeof createSchema>): Promise<void> {
  const db = getDb();
  const found: unknown[][] = [];
  if (data.layout_id != null)
    found.push(await db.select({ id: layouts.id }).from(layouts)
      .where(and(eq(layouts.id, data.layout_id), eq(layouts.projectId, pid))));
  if (data.object_id != null)
    found.push(await db.select({ id: objects.id }).from(objects)
      .where(and(eq(objects.id, data.object_id), eq(objects.projectId, pid))));
  if (data.layout_object_id != null)
    found.push(await db.select({ id: layoutObjects.id }).from(layoutObjects)
      .innerJoin(layouts, eq(layouts.id, layoutObjects.layoutId))
      .where(and(eq(layoutObjects.id, data.layout_object_id), eq(layouts.projectId, pid))));
  if (found.some((rows) => rows.length === 0)) throw AppError.badRequest('feedback_target_not_in_project');
}

/** owner と planner は全部、 書いた人は閉じること以外、 programmer は開いたままの状態の変更だけ。 */
function requireUpdate(role: ProjectRole, isAuthor: boolean, data: z.infer<typeof updateSchema>): void {
  if (role === 'owner' || role === 'planner') return;
  const closes = data.state === 'resolved' || data.state === 'wont-fix';
  const onlyState = data.state !== undefined && Object.keys(data).length === 1;
  if (closes || !(isAuthor || (role === 'programmer' && onlyState))) throw AppError.forbidden('role_required');
}

export function makeFeedbackRouter(): Hono {
  const r = new Hono();

  // list — query で layout / object / state を絞る
  r.get('/', requireAuth, requireRole(ALL_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const projectId = c.req.param('pid');
    if (!projectId) throw AppError.badRequest('project_id_required');
    const page = parsePagination(c.req.query());
    const layout = c.req.query('layout');
    const obj = c.req.query('object');
    const layoutObj = c.req.query('layout_object');
    const state = c.req.query('state');

    const conditions = [eq(objectFeedback.projectId, projectId)];
    if (layout) conditions.push(eq(objectFeedback.layoutId, layout));
    if (obj) conditions.push(eq(objectFeedback.objectId, obj));
    if (layoutObj) conditions.push(eq(objectFeedback.layoutObjectId, layoutObj));
    if (state) conditions.push(eq(objectFeedback.state, state));

    const items = await getDb()
      .select()
      .from(objectFeedback)
      .where(and(...conditions))
      .orderBy(desc(objectFeedback.createdAt), desc(objectFeedback.id))
      .limit(page.limit)
      .offset(page.offset);
    const total = await getDb().$count(objectFeedback, and(...conditions));
    return c.json({ items, total, limit: page.limit, offset: page.offset });
  });

  // single get with comments
  r.get('/:fid', requireAuth, requireRole(ALL_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const fid = c.req.param('fid');
    if (!fid) throw AppError.badRequest('id_required');
    const row = await requireFeedback(c.req.param('pid')!, fid);
    const comments = await getDb()
      .select()
      .from(feedbackComments)
      .where(eq(feedbackComments.feedbackId, fid))
      .orderBy(asc(feedbackComments.createdAt));
    return c.json({ feedback: row, comments });
  });

  // create
  r.post('/', requireAuth, requireRole(WRITE_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const projectId = c.req.param('pid');
    if (!projectId) throw AppError.badRequest('project_id_required');
    const body = await c.req.json().catch(() => null);
    const parsed = createSchema.safeParse(body);
    if (!parsed.success) throw AppError.badRequest('bad_body', parsed.error.flatten());
    await requireTargets(projectId, parsed.data);
    const id = getIdentity(c);
    const newId = ulid();
    await getDb()
      .insert(objectFeedback)
      .values({
        id: newId,
        projectId,
        layoutId: parsed.data.layout_id ?? null,
        objectId: parsed.data.object_id ?? null,
        layoutObjectId: parsed.data.layout_object_id ?? null,
        scenePath: parsed.data.scene_path ?? null,
        worldPosition: parsed.data.world_position ?? null,
        screenPosition: parsed.data.screen_position ?? null,
        title: parsed.data.title,
        body: parsed.data.body ?? null,
        priority: parsed.data.priority ?? 'medium',
        category: parsed.data.category ?? 'question',
        labels: parsed.data.labels ?? [],
        createdBy: id.userId,
      });
    const [row] = await getDb()
      .select()
      .from(objectFeedback)
      .where(eq(objectFeedback.id, newId))
      .limit(1);
    return c.json({ feedback: row }, 201);
  });

  // update — title / body / state / priority 等
  r.patch('/:fid', requireAuth, requireRole(WRITE_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const fid = c.req.param('fid');
    if (!fid) throw AppError.badRequest('id_required');
    const body = await c.req.json().catch(() => null);
    const parsed = updateSchema.safeParse(body);
    if (!parsed.success) throw AppError.badRequest('bad_body', parsed.error.flatten());
    const pid = c.req.param('pid')!;
    const before = await requireFeedback(pid, fid);
    requireUpdate(c.get('projectRole'), before.createdBy === getIdentity(c).userId, parsed.data);

    const patch: Record<string, unknown> = { updatedAt: new Date() };
    if (parsed.data.title !== undefined) patch.title = parsed.data.title;
    if (parsed.data.body !== undefined) patch.body = parsed.data.body;
    if (parsed.data.priority !== undefined) patch.priority = parsed.data.priority;
    if (parsed.data.category !== undefined) patch.category = parsed.data.category;
    if (parsed.data.labels !== undefined) patch.labels = parsed.data.labels;
    if (parsed.data.assignee_user_id !== undefined)
      patch.assigneeUserId = parsed.data.assignee_user_id;
    if (parsed.data.state !== undefined) {
      patch.state = parsed.data.state;
      if (parsed.data.state === 'resolved' || parsed.data.state === 'wont-fix') {
        patch.resolvedAt = new Date();
      } else {
        patch.resolvedAt = null;
      }
    }

    await getDb().update(objectFeedback).set(patch)
      .where(and(eq(objectFeedback.id, fid), eq(objectFeedback.projectId, pid)));
    const [row] = await getDb()
      .select()
      .from(objectFeedback)
      .where(eq(objectFeedback.id, fid))
      .limit(1);
    if (!row) throw AppError.notFound();
    return c.json({ feedback: row });
  });

  // add comment
  r.post('/:fid/comments', requireAuth, requireRole(WRITE_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const fid = c.req.param('fid');
    if (!fid) throw AppError.badRequest('id_required');
    const body = await c.req.json().catch(() => null);
    const parsed = commentSchema.safeParse(body);
    if (!parsed.success) throw AppError.badRequest('bad_body', parsed.error.flatten());
    await requireFeedback(c.req.param('pid')!, fid);
    const id = getIdentity(c);
    const newId = ulid();
    await getDb()
      .insert(feedbackComments)
      .values({
        id: newId,
        feedbackId: fid,
        userId: id.userId,
        displayName: id.displayName,
        body: parsed.data.body,
      });
    const [row] = await getDb()
      .select()
      .from(feedbackComments)
      .where(eq(feedbackComments.id, newId))
      .limit(1);
    return c.json({ comment: row }, 201);
  });

  return r;
}
