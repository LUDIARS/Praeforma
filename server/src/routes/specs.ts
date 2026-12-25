// /api/projects/:pid/specs — specs + targets + acceptance、 楽観ロック付き。
//
// 編集は spec.version を CAS。 prev_version 不一致は 409 Conflict + 最新 version を body に。
// 作成・更新・削除は企画概要書の自動更新へ知らせる (見出し・分類・状態は材料。spec/feature/concept-sheet.md PF-CS-11)。

import { Hono } from 'hono';
import { and, asc, desc, eq, inArray, isNull, ne } from 'drizzle-orm';
import { ulid } from 'ulid';
import { z } from 'zod';
import { getDb, getDbState } from '../db/connection.ts';
import { hasDuplicate, writeTogether } from '../db/write-together.ts';
import { specs, specTargets, specAcceptance } from '../db/schema/spec.ts';
import { type ProjectRole } from '../db/schema/project.ts';
import { requireAuth, getIdentity } from '../middleware/require-auth.ts';
import { requireRole } from '../middleware/require-role.ts';
import { AppError } from '../lib/errors.ts';
import { parsePagination } from '../lib/pagination.ts';
import { recordAudit } from '../lib/audit.ts';
import { requireProjectDomains } from '../lib/project-domain-validation.ts';
import { ignoreMaterialChange, type MaterialChangeListener } from '../lib/concept-sheet-auto-update.ts';
import { contractsSchema, measurementsSchema, parseSpecTerms, specTermIssues } from '../../../shared/spec-terms.ts';

const ALL_ROLES: readonly ProjectRole[] = [
  'owner', 'planner', 'designer', 'programmer', 'reviewer', 'viewer',
];
const EDIT_ROLES: readonly ProjectRole[] = ['owner', 'planner'];

const targetSchema = z.object({
  // 'layout' = シーン (要件定義モードで scene を spec の target にできるよう拡張、 migration 003)
  // 'transition' = 画面遷移 (Screen Flow、 migration 004)
  kind: z.enum(['object', 'domain', 'project', 'layout', 'transition']),
  ref_id: z.string().min(1),
});

const acceptanceItemSchema = z.object({
  id: z.string().optional(),
  ordinal: z.number().int().min(0).optional(),
  text: z.string().min(1).max(2000),
  level: z.enum(['manual', 'assertion', 'event']).optional(),
  expression: z.string().nullish(),
  kind: z.enum(['positive', 'negative']).optional(),
  enabled: z.boolean().optional(),
});

const createSchema = z.object({
  code: z.string().min(1).max(100),
  title: z.string().min(1).max(200),
  description: z.string().max(20000).nullish(),
  priority: z.enum(['must', 'should', 'could', 'wont']).optional(),
  category: z.enum(['behavior', 'appearance', 'data', 'interaction']).optional(),
  preconditions: z.array(z.string()).optional(),
  postconditions: z.array(z.string()).optional(),
  measurements: measurementsSchema.optional(),
  contracts: contractsSchema.optional(),
  status: z.enum(['draft', 'review', 'approved', 'obsolete']).optional(),
  targets: z.array(targetSchema).optional(),
  acceptance: z.array(acceptanceItemSchema).optional(),
});

const updateSchema = z.object({
  prev_version: z.number().int().positive(),
  title: z.string().min(1).max(200).optional(),
  description: z.string().max(20000).nullish(),
  priority: z.enum(['must', 'should', 'could', 'wont']).optional(),
  category: z.enum(['behavior', 'appearance', 'data', 'interaction']).optional(),
  preconditions: z.array(z.string()).optional(),
  postconditions: z.array(z.string()).optional(),
  measurements: measurementsSchema.optional(),
  contracts: contractsSchema.optional(),
  status: z.enum(['draft', 'review', 'approved', 'obsolete']).optional(),
});

const targetsReplaceSchema = z.object({
  targets: z.array(targetSchema),
});

const acceptanceReplaceSchema = z.object({
  items: z.array(acceptanceItemSchema),
});

type Target = z.infer<typeof targetSchema>;
type AcceptanceItem = z.infer<typeof acceptanceItemSchema>;

const hasDuplicateTarget = (targets: readonly Target[]): boolean =>
  hasDuplicate(targets.map((t) => JSON.stringify([t.kind, t.ref_id])));

/** level が manual 以外なら expression が要る (= DB の CHECK にもあるが、 早めに弾く)。 */
function requireExpressions(items: readonly AcceptanceItem[]): void {
  if (items.some((item) => item.level && item.level !== 'manual' && !item.expression))
    throw AppError.badRequest('expression_required_for_non_manual');
}

const targetRows = (sid: string, targets: readonly Target[]) =>
  targets.map((t) => ({ specId: sid, kind: t.kind, refId: t.ref_id }));

const acceptanceRows = (sid: string, items: readonly AcceptanceItem[], id: (item: AcceptanceItem) => string) =>
  items.map((a, i) => ({
    id: id(a),
    specId: sid,
    ordinal: a.ordinal ?? i,
    text: a.text,
    level: a.level ?? 'manual',
    expression: a.expression ?? null,
    kind: a.kind ?? 'positive',
    enabled: a.enabled ?? true,
  }));

export function makeSpecRouter(onChange: MaterialChangeListener = ignoreMaterialChange): Hono {
  const r = new Hono();

  r.get('/', requireAuth, requireRole(ALL_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const pid = c.req.param('pid')!;
    const page = parsePagination(c.req.query());
    const status = c.req.query('status');
    const conds = [eq(specs.projectId, pid), isNull(specs.deletedAt)];
    if (status) conds.push(eq(specs.status, status));
    const items = await getDb()
      .select()
      .from(specs)
      .where(and(...conds))
      .orderBy(desc(specs.updatedAt), desc(specs.id))
      .limit(page.limit)
      .offset(page.offset);
    const total = await getDb().$count(specs, and(...conds));
    return c.json({ items, total, limit: page.limit, offset: page.offset });
  });

  r.get('/:sid', requireAuth, requireRole(ALL_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const sid = c.req.param('sid')!;
    // role は :pid に対して検査されるので、 対象が :pid のものかは自分で絞る (他 project 参照防止)。
    const [row] = await getDb().select().from(specs)
      .where(and(eq(specs.id, sid), eq(specs.projectId, c.req.param('pid')!), isNull(specs.deletedAt)))
      .limit(1);
    if (!row) throw AppError.notFound();
    const targets = await getDb()
      .select()
      .from(specTargets)
      .where(eq(specTargets.specId, sid));
    const acceptance = await getDb()
      .select()
      .from(specAcceptance)
      .where(eq(specAcceptance.specId, sid))
      .orderBy(asc(specAcceptance.ordinal));
    // 未定義の箇所・単位や期間の食い違いを未解決事項として返す (値は補わない)。
    const termIssues = specTermIssues(parseSpecTerms(row.measurements, row.contracts));
    return c.json({ spec: row, targets, acceptance, term_issues: termIssues });
  });

  r.post('/', requireAuth, requireRole(EDIT_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const pid = c.req.param('pid')!;
    const body = await c.req.json().catch(() => null);
    const parsed = createSchema.safeParse(body);
    if (!parsed.success) throw AppError.badRequest('bad_body', parsed.error.flatten());

    const targets = parsed.data.targets ?? [];
    const acceptance = parsed.data.acceptance ?? [];
    if (hasDuplicateTarget(targets)) throw AppError.badRequest('target_duplicated');
    requireExpressions(acceptance);

    // code unique check
    await requireProjectDomains(pid, targets.filter((target) => target.kind === 'domain').map((target) => target.ref_id));

    const existing = await getDb()
      .select()
      .from(specs)
      .where(and(eq(specs.projectId, pid), eq(specs.code, parsed.data.code)))
      .limit(1);
    if (existing.length > 0) throw AppError.conflict('spec_code_exists');

    const sid = ulid();
    const id = getIdentity(c);
    await writeTogether((db) => [
      db.insert(specs).values({
        id: sid,
        projectId: pid,
        code: parsed.data.code,
        title: parsed.data.title,
        description: parsed.data.description ?? null,
        priority: parsed.data.priority ?? 'should',
        category: parsed.data.category ?? 'behavior',
        preconditions: parsed.data.preconditions ?? [],
        postconditions: parsed.data.postconditions ?? [],
        measurements: parsed.data.measurements ?? [],
        contracts: parsed.data.contracts ?? [],
        status: parsed.data.status ?? 'draft',
        createdBy: id.userId,
      }),
      ...(targets.length > 0 ? [db.insert(specTargets).values(targetRows(sid, targets))] : []),
      ...(acceptance.length > 0 ? [db.insert(specAcceptance).values(acceptanceRows(sid, acceptance, () => ulid()))] : []),
    ]);

    await recordAudit({
      projectId: pid,
      actor: id,
      action: 'spec.create',
      targetKind: 'spec',
      targetId: sid,
      meta: { code: parsed.data.code, title: parsed.data.title },
    });
    onChange(pid);
    const [row] = await getDb().select().from(specs).where(eq(specs.id, sid)).limit(1);
    return c.json({ spec: row }, 201);
  });

  r.patch('/:sid', requireAuth, requireRole(EDIT_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const pid = c.req.param('pid')!;
    const sid = c.req.param('sid')!;
    const body = await c.req.json().catch(() => null);
    const parsed = updateSchema.safeParse(body);
    if (!parsed.success) throw AppError.badRequest('bad_body', parsed.error.flatten());

    // 対象が :pid のものかを絞ってから CAS する (他 project の spec を書き換えられない)。
    const scope = and(eq(specs.id, sid), eq(specs.projectId, pid), isNull(specs.deletedAt));
    // 楽観ロック CAS
    const [before] = await getDb().select().from(specs).where(scope).limit(1);
    if (!before) throw AppError.notFound();
    const conflict = (version: number) => AppError.conflict('version_conflict', {
      server_version: version,
      provided_version: parsed.data.prev_version,
    });
    if (before.version !== parsed.data.prev_version) throw conflict(before.version);

    const patch: Record<string, unknown> = {
      version: before.version + 1,
      updatedAt: new Date(),
    };
    if (parsed.data.title !== undefined) patch.title = parsed.data.title;
    if (parsed.data.description !== undefined) patch.description = parsed.data.description;
    if (parsed.data.priority !== undefined) patch.priority = parsed.data.priority;
    if (parsed.data.category !== undefined) patch.category = parsed.data.category;
    if (parsed.data.preconditions !== undefined) patch.preconditions = parsed.data.preconditions;
    if (parsed.data.postconditions !== undefined) patch.postconditions = parsed.data.postconditions;
    if (parsed.data.measurements !== undefined) patch.measurements = parsed.data.measurements;
    if (parsed.data.contracts !== undefined) patch.contracts = parsed.data.contracts;
    if (parsed.data.status !== undefined) patch.status = parsed.data.status;

    // 版を条件に入れて書く。 読んだ後に別の更新が入っていたら 1 行も当たらない
    const written = await getDb().update(specs).set(patch)
      .where(and(scope, eq(specs.version, before.version))).returning({ id: specs.id });
    if (written.length === 0) {
      const [now] = await getDb().select({ version: specs.version }).from(specs).where(scope).limit(1);
      throw now ? conflict(now.version) : AppError.notFound();
    }
    await recordAudit({
      projectId: pid,
      actor: getIdentity(c),
      action: 'spec.update',
      targetKind: 'spec',
      targetId: sid,
      meta: { from_version: before.version, to_version: before.version + 1 },
    });
    onChange(pid);
    const [row] = await getDb().select().from(specs).where(scope).limit(1);
    return c.json({ spec: row });
  });

  r.delete('/:sid', requireAuth, requireRole(EDIT_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const pid = c.req.param('pid')!;
    const sid = c.req.param('sid')!;
    await getDb()
      .update(specs)
      .set({ deletedAt: new Date(), updatedAt: new Date() })
      .where(and(eq(specs.id, sid), eq(specs.projectId, pid)));
    await recordAudit({
      projectId: pid,
      actor: getIdentity(c),
      action: 'spec.delete',
      targetKind: 'spec',
      targetId: sid,
    });
    onChange(pid);
    return c.json({ ok: true });
  });

  // ── targets ────────────────────────────────────────────────────────

  r.put('/:sid/targets', requireAuth, requireRole(EDIT_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const pid = c.req.param('pid')!;
    const sid = c.req.param('sid')!;
    const body = await c.req.json().catch(() => null);
    const parsed = targetsReplaceSchema.safeParse(body);
    if (!parsed.success) throw AppError.badRequest('bad_body', parsed.error.flatten());
    if (hasDuplicateTarget(parsed.data.targets)) throw AppError.badRequest('target_duplicated');
    // 対象 spec と domain target が :pid のものであることを確認する (他 project 参照防止)。
    const [target] = await getDb().select({ id: specs.id }).from(specs)
      .where(and(eq(specs.id, sid), eq(specs.projectId, pid), isNull(specs.deletedAt))).limit(1);
    if (!target) throw AppError.notFound();
    const domainRefs = parsed.data.targets.filter((t) => t.kind === 'domain').map((t) => t.ref_id);
    if (domainRefs.length > 0) await requireProjectDomains(pid, domainRefs);
    await writeTogether((db) => [
      db.delete(specTargets).where(eq(specTargets.specId, sid)),
      ...(parsed.data.targets.length > 0 ? [db.insert(specTargets).values(targetRows(sid, parsed.data.targets))] : []),
    ], { table: 'specs', id: sid });
    await recordAudit({
      projectId: pid,
      actor: getIdentity(c),
      action: 'spec.targets_replace',
      targetKind: 'spec',
      targetId: sid,
      meta: { count: parsed.data.targets.length },
    });
    const rows = await getDb().select().from(specTargets).where(eq(specTargets.specId, sid));
    return c.json({ targets: rows });
  });

  // ── acceptance ─────────────────────────────────────────────────────

  r.put('/:sid/acceptance', requireAuth, requireRole(EDIT_ROLES), async (c) => {
    if (!getDbState().ok) throw AppError.internal('db_unavailable');
    const pid = c.req.param('pid')!;
    const sid = c.req.param('sid')!;
    const body = await c.req.json().catch(() => null);
    const parsed = acceptanceReplaceSchema.safeParse(body);
    if (!parsed.success) throw AppError.badRequest('bad_body', parsed.error.flatten());

    requireExpressions(parsed.data.items);
    const ids = parsed.data.items.flatMap((item) => (item.id === undefined ? [] : [item.id]));
    if (hasDuplicate(ids)) throw AppError.badRequest('acceptance_id_duplicated');

    // 対象 spec が :pid のものであることを確認する (他 project 参照防止)。
    const [target] = await getDb().select({ id: specs.id }).from(specs)
      .where(and(eq(specs.id, sid), eq(specs.projectId, pid), isNull(specs.deletedAt))).limit(1);
    if (!target) throw AppError.notFound();

    const { items } = parsed.data;
    if (ids.length > 0) {
      const [taken] = await getDb().select({ id: specAcceptance.id }).from(specAcceptance)
        .where(and(inArray(specAcceptance.id, ids), ne(specAcceptance.specId, sid))).limit(1);
      if (taken) throw AppError.conflict('acceptance_id_taken');
    }
    await writeTogether((db) => [
      db.delete(specAcceptance).where(eq(specAcceptance.specId, sid)),
      ...(items.length > 0 ? [db.insert(specAcceptance).values(acceptanceRows(sid, items, (a) => a.id ?? ulid()))] : []),
    ], { table: 'specs', id: sid });
    await recordAudit({
      projectId: pid,
      actor: getIdentity(c),
      action: 'spec.acceptance_replace',
      targetKind: 'spec',
      targetId: sid,
      meta: { count: parsed.data.items.length },
    });
    const rows = await getDb()
      .select()
      .from(specAcceptance)
      .where(eq(specAcceptance.specId, sid))
      .orderBy(asc(specAcceptance.ordinal));
    return c.json({ acceptance: rows });
  });

  return r;
}
