import { Hono } from 'hono';
import { bodyLimit } from 'hono/body-limit';
import { z } from 'zod';
import { requireAuth } from '../middleware/require-auth.ts';
import { requireRole } from '../middleware/require-role.ts';
import { versionRows } from '../db/spec-version-store.ts';
import type { ProjectRole } from '../db/schema/project.ts';
import { AppError } from '../lib/errors.ts';
import { parsePagination } from '../lib/pagination.ts';
import { bindUnitySceneSpec, readSceneRequirements, unbindUnitySceneSpec } from '../lib/unity-scene-specs.ts';

const readRoles: readonly ProjectRole[] = ['owner', 'planner', 'designer', 'programmer', 'reviewer', 'viewer'];
const editRoles: readonly ProjectRole[] = ['owner', 'planner'];
const bindInput = z.object({
  scenePath: z.string().min(1).max(1024)
    .refine((path) => /^(Assets|Packages)\/.+\.unity$/i.test(path) &&
      !/[\\\u0000-\u001f]/.test(path) && !path.split('/').some((part) => !part || part === '.' || part === '..')),
}).strict();

function sceneGuid(guid: string): string {
  if (!/^[a-f\d]{32}$/i.test(guid) || /^0{32}$/.test(guid)) throw AppError.badRequest('invalid_scene_guid');
  return guid.toLowerCase();
}

export function makeUnitySceneSpecRouter(): Hono {
  const router = new Hono();
  router.use('*', requireAuth, requireRole(readRoles), bodyLimit({ maxSize: 8192 }));
  router.use('*', async (c, next) => {
    const [project] = await versionRows('SELECT id FROM projects WHERE id=? AND deleted_at IS NULL', [c.req.param('pid')!]);
    if (!project) throw AppError.notFound('project_not_found');
    await next();
  });
  router.get('/:guid', async (c) => {
    const { limit, offset } = parsePagination(c.req.query());
    if (!Number.isSafeInteger(limit) || !Number.isSafeInteger(offset)) throw AppError.badRequest('invalid_page');
    const requirements = await readSceneRequirements(c.req.param('pid')!, sceneGuid(c.req.param('guid')), limit, offset);
    return c.json({ ...requirements, canEdit: editRoles.includes(c.get('projectRole')) });
  });
  router.put('/:guid/:specId', requireRole(editRoles), async (c) => {
    const input = bindInput.safeParse(await c.req.json().catch(() => null));
    if (!input.success) throw AppError.badRequest('invalid_scene_path');
    await bindUnitySceneSpec(c.req.param('pid')!, sceneGuid(c.req.param('guid')), c.req.param('specId'), input.data.scenePath);
    return c.json({ ok: true });
  });
  router.delete('/:guid/:specId', requireRole(editRoles), async (c) => {
    await unbindUnitySceneSpec(c.req.param('pid')!, sceneGuid(c.req.param('guid')), c.req.param('specId'));
    return c.json({ ok: true });
  });
  return router;
}
