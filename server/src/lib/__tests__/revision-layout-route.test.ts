import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Hono } from 'hono';
import type { LayoutLink, LiveReviewLayoutAnnotation, RevisionTask } from '../../../../shared/live-review.ts';
import type { SceneDocument } from '../../../../shared/scene-editor.ts';
import { submission, submissionId } from './live-review-fixture.ts';
process.env.PRAEFORMA_LOCAL_MODE = '1';

interface Sqlite { prepare(sql: string): { all(...args: unknown[]): Record<string, unknown>[]; run(...args: unknown[]): unknown }; exec(sql: string): void; close(): void }

const element = (id: string, source: string | null, x = 10) => ({
  id, frame_id: 'f1', kind: 'box' as const, label: id, x, y: 20, width: 100, height: 40, sample_text: null,
  dynamic: source === null ? null : { enabled: true, source, update_condition: null }, follow: null,
});

/** 16:9 frame of 1280×720 (the shots are 1920×1080 unless they test the aspect). */
const scene: SceneDocument = {
  canvas: {
    revision: 1,
    frames: [{ id: 'f1', name: 'Home', description: '', states: [], x: 0, y: 0, width: 1280, height: 720, viewport: { width: 1280, height: 720 } }],
    elements: [element('e_hp', 'hud/hp_bar'), element('e_dup1', 'hud/dup'), element('e_dup2', 'hud/dup'), element('el_mp', null, 30),
      element('e_xp', 'hud/xp')],
    transitions: [],
  },
  sources: [],
};

const move = (id: string, shotId: string, targetId: string, toRect: [number, number, number, number], pfId?: string): LiveReviewLayoutAnnotation => ({
  id, shotId, kind: 'layout', note: `${id} を動かす`, rect: [100, 100, 1000, 500], toRect,
  target: { kind: 'ui', id: targetId, label: targetId, ...(pfId ? { attrs: { pfId } } : {}) },
});

test('PF-LR-6..8: "シーンに反映" moves only the linked element, records it once and changes nothing on refusal', async () => {
  const { initLocalDb, getDb, getLocalSqlite } = await import('../../db/connection.ts');
  const { projects, projectMembers } = await import('../../db/schema/project.ts');
  const { enableLocalAuth } = await import('../../middleware/require-auth.ts');
  const { makeRevisionTaskRouter } = await import('../../routes/revision-tasks.ts');
  const { AppError } = await import('../errors.ts');
  const state = await initLocalDb(':memory:'); assert.equal(state.ok, true, state.error ?? undefined);
  const sqlite = getLocalSqlite() as unknown as Sqlite;
  try {
    const identify = (userId: string) => enableLocalAuth({ userId, displayName: null, role: 'user', projectKey: null });
    identify('author');
    await getDb().insert(projects).values([{ id: 'p', name: 'One', orgId: 'test', ownerUserId: 'author' }]);
    await getDb().insert(projectMembers).values([{ id: 'm1', projectId: 'p', userId: 'author', role: 'owner' },
      { id: 'm2', projectId: 'p', userId: 'coder', role: 'programmer' }, { id: 'm3', projectId: 'p', userId: 'plan', role: 'planner' }]);
    sqlite.prepare('INSERT INTO layouts(id,project_id,name) VALUES(?,?,?)').run('home', 'p', 'Home');
    sqlite.prepare('INSERT INTO scene_documents(layout_id,project_id,payload,revision,updated_at) VALUES(?,?,?,?,?)')
      .run('home', 'p', JSON.stringify(scene), 1, Date.now());

    const mount = (forwarded: boolean) => {
      const app = new Hono();
      app.onError((e) => new Response(JSON.stringify({ error: e.message }), { status: e instanceof AppError ? e.status : 500 }));
      app.route('/projects/:pid/revision-tasks', makeRevisionTaskRouter({ sceneWritesForwarded: () => forwarded }));
      return app;
    };
    const app = mount(false);
    const cpp = mount(true);
    const send = (method: string, path: string, body?: unknown, target = app) => target.request(path,
      { method, ...(body ? { headers: { 'content-type': 'application/json' }, body: JSON.stringify(body) } : {}) });
    const storedScene = () => {
      const [row] = sqlite.prepare('SELECT payload,revision FROM scene_documents WHERE layout_id=?').all('home');
      return { revision: Number(row!.revision), document: JSON.parse(String(row!.payload)) as SceneDocument };
    };
    const storedTask = (id: string) => sqlite.prepare('SELECT revision,status,layout_applied FROM spec_revision_tasks WHERE id=?').all(id)[0]!;
    const errorOf = async (response: Response) => ((await response.json()) as { error: string }).error;

    // ── a submission with layout annotations (PF-LR-6: registering applies nothing) ──
    const body = submission({ clientSubmissionId: submissionId(1) });
    body.shots = [
      { ...body.shots[0]!, scene: { name: 'ホーム', layoutId: 'home', frameId: 'f1' } },
      { id: 's2', scene: { layoutId: 'home', frameId: 'f1' }, viewport: { width: 1000, height: 1000, scale: 1 } },
      { id: 's3', viewport: { width: 1920, height: 1080, scale: 1 } },
    ];
    body.annotations = [
      move('a1', 's1', 'hud/hp_bar', [500, 1000, 2000, 500]),
      move('a2', 's1', 'hud/dup', [0, 0, 1000, 1000]),
      move('a3', 's1', 'hud/mp', [5000, 5000, 1000, 1000], 'el_mp'),
      move('a4', 's2', 'hud/xp', [0, 0, 1000, 1000]),
      move('a5', 's3', 'hud/none', [0, 0, 1000, 1000]),
      { id: 'a6', shotId: 's1', kind: 'select', note: '選択', rect: [0, 0, 100, 100] },
    ];
    let response = await app.request('/projects/p/revision-tasks',
      { method: 'POST', headers: { 'content-type': 'application/json' }, body: JSON.stringify(body) });
    assert.equal(response.status, 201);
    const task = ((await response.json()) as { task: RevisionTask }).task;
    assert.deepEqual(task.layoutApplied, []);
    assert.equal(storedScene().revision, 1);
    const [fragment] = sqlite.prepare('SELECT content FROM spec_fragments WHERE id=?').all(task.fragmentId);
    assert.ok(String(fragment!.content).includes('1. [配置: hud/hp_bar] (100, 100, 1000, 500) → (500, 1000, 2000, 500) a1 を動かす'));

    // ── the detail tells which annotations link to a scene element ──
    response = await send('GET', `/projects/p/revision-tasks/${task.id}`);
    const detail = await response.json() as { layoutLinks: Record<string, LayoutLink>; canApplyLayout: boolean };
    assert.equal(detail.canApplyLayout, true);
    assert.deepEqual(detail.layoutLinks.a1, { linked: true, layoutId: 'home', frameId: 'f1', elementId: 'e_hp', sceneRevision: 1 });
    assert.deepEqual(detail.layoutLinks.a2, { linked: false, reason: 'revision_layout_not_linked' });
    assert.deepEqual(detail.layoutLinks.a3, { linked: true, layoutId: 'home', frameId: 'f1', elementId: 'el_mp', sceneRevision: 1 });
    assert.deepEqual(detail.layoutLinks.a4, { linked: false, reason: 'revision_layout_aspect_mismatch' });
    assert.deepEqual(detail.layoutLinks.a5, { linked: false, reason: 'revision_layout_not_linked' });
    assert.equal(detail.layoutLinks.a6, undefined);

    // ── PF-LR-6: a status change does not apply either ──
    response = await send('PATCH', `/projects/p/revision-tasks/${task.id}`, { expectedRevision: 1, status: 'in_progress' });
    assert.equal(response.status, 200);
    assert.equal(storedScene().revision, 1);
    const apply = (aid: string, expectedRevision: number, expectedSceneRevision: number, target = app) =>
      send('POST', `/projects/p/revision-tasks/${task.id}/annotations/${aid}/apply-to-scene`, { expectedRevision, expectedSceneRevision }, target);

    // ── permission: the scene save roles (owner / planner) ──
    identify('coder');
    assert.equal((await apply('a1', 2, 1)).status, 403);
    identify('author');

    // ── refusals leave the scene and the task as they were ──
    const unchanged = () => {
      const now = storedScene();
      assert.equal(now.revision, 1);
      assert.deepEqual(now.document.canvas.elements, scene.canvas.elements);
      const row = storedTask(task.id);
      assert.equal(Number(row.revision), 2); assert.equal(row.layout_applied, '[]');
    };
    for (const [aid, code] of [['a2', 'revision_layout_not_linked'], ['a4', 'revision_layout_aspect_mismatch'],
      ['a5', 'revision_layout_not_linked']] as const) {
      response = await apply(aid, 2, 1);
      assert.equal(response.status, 409, aid); assert.equal(await errorOf(response), code);
    }
    response = await apply('a1', 1, 1);
    assert.equal(response.status, 409); assert.equal(await errorOf(response), 'revision_task_revision_conflict');
    response = await apply('a1', 2, 5);
    assert.equal(response.status, 409); assert.equal(await errorOf(response), 'scene_revision_conflict');
    assert.equal((await apply('a6', 2, 1)).status, 400);
    assert.equal((await apply('missing', 2, 1)).status, 404);
    assert.equal((await send('POST', `/projects/p/revision-tasks/${task.id}/annotations/a1/apply-to-scene`, { expectedRevision: 2 })).status, 400);
    unchanged();

    // ── C++ configuration: refused until the route moves to C++ (§8.7) ──
    response = await apply('a1', 2, 1, cpp);
    assert.equal(response.status, 409); assert.equal(await errorOf(response), 'revision_layout_apply_unavailable');
    const cppDetail = await (await send('GET', `/projects/p/revision-tasks/${task.id}`, undefined, cpp)).json() as
      { layoutLinks: Record<string, LayoutLink>; canApplyLayout: boolean };
    assert.equal(cppDetail.canApplyLayout, false);
    assert.deepEqual(cppDetail.layoutLinks.a1, { linked: false, reason: 'revision_layout_apply_unavailable' });
    unchanged();

    // ── a failure after the scene write rolls both back (one transaction) ──
    sqlite.exec("CREATE TRIGGER fail_layout_applied BEFORE UPDATE OF layout_applied ON spec_revision_tasks BEGIN SELECT RAISE(ABORT, 'boom'); END");
    assert.equal((await apply('a1', 2, 1)).status, 500);
    sqlite.exec('DROP TRIGGER fail_layout_applied');
    unchanged();

    // ── success: toRect × frame size, the other elements untouched, recorded once ──
    response = await apply('a1', 2, 1);
    assert.equal(response.status, 200);
    const applied = await response.json() as { task: RevisionTask; elementId: string };
    assert.equal(applied.elementId, 'e_hp');
    let now = storedScene();
    assert.equal(now.revision, 2); assert.equal(now.document.canvas.revision, 2);
    const hp = now.document.canvas.elements.find((item) => item.id === 'e_hp')!;
    assert.deepEqual([hp.x, hp.y, hp.width, hp.height], [64, 72, 256, 36]);
    for (const other of now.document.canvas.elements.filter((item) => item.id !== 'e_hp')) {
      assert.deepEqual(other, scene.canvas.elements.find((item) => item.id === other.id));
    }
    assert.equal(applied.task.status, 'in_progress');
    assert.equal(applied.task.revision, 3);
    assert.equal(applied.task.layoutApplied.length, 1);
    assert.equal(applied.task.layoutApplied[0]!.annotationId, 'a1');
    assert.equal(applied.task.layoutApplied[0]!.sceneRevision, 2);
    assert.equal(applied.task.layoutApplied[0]!.appliedBy, 'author');
    const [audit] = sqlite.prepare("SELECT target_id,meta FROM audit_log WHERE action='scene.save'").all();
    assert.equal(audit!.target_id, 'home');
    assert.deepEqual(JSON.parse(String(audit!.meta)), { revision: 2, source: 'revision-task', taskId: task.id, annotationId: 'a1', elementId: 'e_hp' });

    // ── PF-LR-8: the same annotation a second time ──
    response = await apply('a1', 3, 2);
    assert.equal(response.status, 409); assert.equal(await errorOf(response), 'revision_layout_already_applied');

    // ── linked by target.attrs.pfId when no dynamic.source matches; planner may apply ──
    identify('plan');
    response = await apply('a3', 3, 2);
    assert.equal(response.status, 200);
    now = storedScene();
    const mp = now.document.canvas.elements.find((item) => item.id === 'el_mp')!;
    assert.deepEqual([mp.x, mp.y, mp.width, mp.height], [640, 360, 128, 72]);
    assert.equal(now.revision, 3);
    const final = JSON.parse(String(storedTask(task.id).layout_applied)) as Array<{ annotationId: string; appliedBy: string }>;
    assert.deepEqual(final.map((entry) => [entry.annotationId, entry.appliedBy]), [['a1', 'author'], ['a3', 'plan']]);
  } finally { sqlite.close(); }
});
