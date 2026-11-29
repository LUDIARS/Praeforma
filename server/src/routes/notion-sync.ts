import { Hono } from 'hono';
import { bodyLimit } from 'hono/body-limit';
import { z } from 'zod';
import { requireAuth, getIdentity } from '../middleware/require-auth.ts';
import { requireRole } from '../middleware/require-role.ts';
import { versionRows } from '../db/spec-version-store.ts';
import { AppError } from '../lib/errors.ts';
import { notionSettingsInput } from '../lib/notion-board.ts';
import type { NotionSync } from '../lib/notion-sync.ts';

const releaseInput = z.object({
  kind: z.enum(['spec', 'sprint', 'disposition']),
  entityId: z.string().min(1).max(200),
  confirmedAbsent: z.literal(true),
}).strict();

export function makeNotionSyncRouter(sync: NotionSync): Hono {
  const router = new Hono();
  router.use('*', requireAuth, requireRole(['owner', 'planner']), bodyLimit({ maxSize: 4096 }));
  router.use('*', async (context, next) => {
    const [project] = await versionRows('SELECT id FROM projects WHERE id=? AND deleted_at IS NULL', [context.req.param('pid')!]);
    if (!project) throw AppError.notFound('project_not_found');
    await next();
  });
  router.get('/', async (c) => c.json(await sync.status(c.req.param('pid')!)));
  router.put('/', async (c) => {
    const input = notionSettingsInput.safeParse(await c.req.json().catch(() => null));
    if (!input.success) throw AppError.badRequest('invalid_notion_settings');
    return c.json(await sync.configure(c.req.param('pid')!, getIdentity(c).userId, input.data));
  });
  router.post('/run', async (c) => {
    try {
      return c.json(await sync.run(c.req.param('pid')!, getIdentity(c).userId));
    } catch (error) {
      if (error instanceof AppError && error.message === 'notion_rate_limited') {
        const { retryAt } = error.detail as { retryAt: string };
        c.header('Retry-After', String(Math.max(1, Math.ceil((Date.parse(retryAt) - Date.now()) / 1000))));
      }
      throw error;
    }
  });
  router.post('/retry-confirmed-absent', async (c) => {
    const input = releaseInput.safeParse(await c.req.json().catch(() => null));
    if (!input.success) throw AppError.badRequest('notion_absence_confirmation_required');
    const { kind, entityId } = input.data;
    await sync.allowRetry(c.req.param('pid')!, getIdentity(c).userId, kind, entityId);
    return c.json({ ok: true });
  });
  return router;
}
