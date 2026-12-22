import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Hono } from 'hono';
import type { RevisionTask } from '../../../../shared/live-review.ts';
import { imageBase64, JPEG_HEAD, submission, submissionId } from './live-review-fixture.ts';
process.env.PRAEFORMA_LOCAL_MODE = '1';

interface Sqlite { prepare(sql: string): { all(...args: unknown[]): Record<string, unknown>[]; run(...args: unknown[]): unknown }; exec(sql: string): void; close(): void }

test('PF-LR-1..5: register, replay, scope, update and delete images of revision tasks', async () => {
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
    await getDb().insert(projects).values([{ id: 'p', name: 'One', orgId: 'test', ownerUserId: 'author' },
      { id: 'q', name: 'Two', orgId: 'test', ownerUserId: 'author' }]);
    await getDb().insert(projectMembers).values([{ id: 'm1', projectId: 'p', userId: 'author', role: 'owner' },
      { id: 'm2', projectId: 'q', userId: 'author', role: 'owner' }, { id: 'm3', projectId: 'p', userId: 'reader', role: 'viewer' },
      { id: 'm4', projectId: 'p', userId: 'other', role: 'programmer' }]);
    sqlite.prepare('INSERT INTO layouts(id,project_id,name) VALUES(?,?,?)').run('home', 'p', 'Home');
    sqlite.prepare('INSERT INTO layouts(id,project_id,name) VALUES(?,?,?)').run('away', 'q', 'Away');

    const app = new Hono();
    app.onError((e) => new Response(JSON.stringify({ error: e.message }), { status: e instanceof AppError ? e.status : 500 }));
    app.route('/projects/:pid/revision-tasks', makeRevisionTaskRouter());
    const tiny = new Hono();
    tiny.onError((e) => new Response(JSON.stringify({ error: e.message }), { status: e instanceof AppError ? e.status : 500 }));
    tiny.route('/projects/:pid/revision-tasks', makeRevisionTaskRouter({ imageStorageLimitBytes: 10 }));

    const post = (raw: string, target = app, pid = 'p') => target.request(`/projects/${pid}/revision-tasks`,
      { method: 'POST', headers: { 'content-type': 'application/json' }, body: raw });
    const send = (method: string, path: string, body?: unknown) => app.request(path,
      { method, ...(body ? { headers: { 'content-type': 'application/json' }, body: JSON.stringify(body) } : {}) });
    const count = (sql: string, ...args: unknown[]) => Number(sqlite.prepare(sql).all(...args)[0]!.n);

    // ── create (PF-LR-2 fragment in the same registration) ──
    const first = submission({ clientSubmissionId: submissionId(1) });
    first.shots[0] = { ...first.shots[0]!, scene: { name: 'ホーム', layoutId: 'home' } };
    const raw = JSON.stringify(first);
    let response = await post(raw);
    assert.equal(response.status, 201);
    const created = await response.json() as { task: RevisionTask; replayed: boolean; warnings: string[] };
    assert.equal(created.replayed, false); assert.deepEqual(created.warnings, []);
    const task = created.task;
    assert.equal(task.title, '「ホーム」への指摘 2 件'); assert.equal(task.status, 'open'); assert.equal(task.layoutId, 'home');
    assert.equal(task.sceneName, 'Home'); assert.equal(task.annotationCount, 2); assert.equal(task.revision, 1);
    const [fragment] = sqlite.prepare('SELECT content,source,source_event_id,created_by FROM spec_fragments WHERE id=?').all(task.fragmentId);
    assert.equal(fragment!.source, 'live-review'); assert.equal(fragment!.source_event_id, submissionId(1));
    assert.equal(fragment!.created_by, 'author');
    assert.ok(String(fragment!.content).endsWith(`\n仕様修正タスク: ${task.id}`));
    assert.equal(count('SELECT COUNT(*) AS n FROM spec_revision_task_images WHERE task_id=?', task.id), 1);

    // ── PF-LR-1 idempotent resend on the raw bytes ──
    response = await post(raw);
    assert.equal(response.status, 200);
    const replay = await response.json() as { task: RevisionTask; replayed: boolean };
    assert.equal(replay.replayed, true); assert.equal(replay.task.id, task.id);
    // the same JSON with different whitespace is a different body
    assert.equal((await post(JSON.stringify(first, null, 2))).status, 409);
    identify('other');
    assert.equal((await post(raw)).status, 409);
    identify('author');
    assert.equal(count('SELECT COUNT(*) AS n FROM spec_revision_tasks'), 1);
    assert.equal(count("SELECT COUNT(*) AS n FROM spec_fragments WHERE source='live-review'"), 1);

    // ── unknown layout (another project's id) is registered with a warning ──
    const away = submission({ clientSubmissionId: submissionId(2) });
    away.shots[0] = { ...away.shots[0]!, scene: { layoutId: 'away' } };
    response = await post(JSON.stringify(away));
    assert.equal(response.status, 201);
    const awayBody = await response.json() as { task: RevisionTask; warnings: string[] };
    assert.deepEqual(awayBody.warnings, ['unknown_layout']); assert.equal(awayBody.task.layoutId, null);
    assert.equal(awayBody.task.title, '「AdventureCube」への指摘 2 件');
    const awayDetail = await (await send('GET', `/projects/p/revision-tasks/${awayBody.task.id}`)).json() as { payload: { shots: Array<{ scene?: { layoutId?: string } }> } };
    assert.equal(awayDetail.payload.shots[0]!.scene!.layoutId, 'away');

    // ── validation ──
    assert.equal((await post('{not json')).status, 400);
    const badSignature = submission({ clientSubmissionId: submissionId(3) });
    badSignature.shots[0] = { ...badSignature.shots[0]!, image: { contentType: 'image/png', dataBase64: imageBase64(JPEG_HEAD) } };
    assert.equal((await post(JSON.stringify(badSignature))).status, 400);
    assert.equal((await post(JSON.stringify({ ...submission({ clientSubmissionId: submissionId(4) }), shots: [] }))).status, 400);

    // ── project storage limit: registered without images ──
    response = await post(JSON.stringify(submission({ clientSubmissionId: submissionId(5) })), tiny);
    assert.equal(response.status, 201);
    const full = await response.json() as { task: RevisionTask; warnings: string[] };
    assert.deepEqual(full.warnings, ['images_dropped_storage_full']);
    assert.equal(count('SELECT COUNT(*) AS n FROM spec_revision_task_images WHERE task_id=?', full.task.id), 0);

    // ── PF-LR-2: a failure after the fragment insert leaves nothing behind ──
    sqlite.exec("CREATE TRIGGER fail_images BEFORE INSERT ON spec_revision_task_images BEGIN SELECT RAISE(ABORT, 'boom'); END");
    response = await post(JSON.stringify(submission({ clientSubmissionId: submissionId(6) })));
    assert.equal(response.status, 500);
    sqlite.exec('DROP TRIGGER fail_images');
    assert.equal(count('SELECT COUNT(*) AS n FROM spec_revision_tasks WHERE source_event_id=?', submissionId(6)), 0);
    assert.equal(count('SELECT COUNT(*) AS n FROM spec_fragments WHERE source_event_id=?', submissionId(6)), 0);
    // a fragment registered first under the same submission id makes the task registration conflict as a whole
    sqlite.prepare(`INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by,created_at)
      VALUES('f-pre','p','pre','live-review',?,'author',0)`).run(submissionId(7));
    assert.equal((await post(JSON.stringify(submission({ clientSubmissionId: submissionId(7) })))).status, 409);
    assert.equal(count('SELECT COUNT(*) AS n FROM spec_revision_tasks WHERE source_event_id=?', submissionId(7)), 0);

    // ── roles ──
    identify('reader');
    assert.equal((await post(JSON.stringify(submission({ clientSubmissionId: submissionId(8) })))).status, 403);
    assert.equal((await send('GET', '/projects/p/revision-tasks')).status, 200);
    assert.equal((await send('PATCH', `/projects/p/revision-tasks/${task.id}`, { expectedRevision: 1, status: 'in_progress' })).status, 403);
    identify('author');

    // ── list: newest first, no payload, counts and filters ──
    let list = await (await send('GET', '/projects/p/revision-tasks?limit=1')).json() as { items: Array<Record<string, unknown>>; hasMore: boolean; counts: Record<string, number> };
    assert.equal(list.items.length, 1); assert.equal(list.hasMore, true); assert.equal(list.counts.open, 3);
    assert.ok(!('payload' in list.items[0]!));
    list = await (await send('GET', '/projects/p/revision-tasks?layout_id=home')).json() as typeof list;
    assert.deepEqual(list.items.map((item) => item.id), [task.id]);
    assert.equal((await send('GET', '/projects/p/revision-tasks?status=done')).status, 400);

    // ── PF-LR-4: tasks belong to the URL project ──
    assert.equal((await send('GET', `/projects/q/revision-tasks/${task.id}`)).status, 404);
    assert.equal((await send('GET', `/projects/q/revision-tasks/${task.id}/images/s1`)).status, 404);
    assert.equal((await send('PATCH', `/projects/q/revision-tasks/${task.id}`, { expectedRevision: 1, status: 'rejected' })).status, 404);
    assert.equal((await send('DELETE', `/projects/q/revision-tasks/${task.id}/images/s1`)).status, 404);
    assert.equal((await send('GET', '/projects/missing/revision-tasks')).status, 403);

    // ── detail and image ──
    const detail = await (await send('GET', `/projects/p/revision-tasks/${task.id}`)).json() as { images: Array<{ shotId: string; url: string | null }>; payload: { annotations: unknown[] } };
    assert.equal(detail.payload.annotations.length, 2);
    assert.equal(detail.images[0]!.url, `/api/projects/p/revision-tasks/${task.id}/images/s1`);
    response = await send('GET', `/projects/p/revision-tasks/${task.id}/images/s1`);
    assert.equal(response.status, 200);
    assert.equal(response.headers.get('content-type'), 'image/jpeg');
    assert.equal(response.headers.get('x-content-type-options'), 'nosniff');
    assert.equal(response.headers.get('content-security-policy'), "default-src 'none'; sandbox");
    assert.deepEqual([...new Uint8Array(await response.arrayBuffer()).slice(0, 4)], JPEG_HEAD);

    // ── PF-LR-3: transitions and revisions ──
    const patch = async (body: Record<string, unknown>, tid = task.id) => send('PATCH', `/projects/p/revision-tasks/${tid}`, body);
    assert.equal((await patch({ expectedRevision: 1, status: 'resolved' })).status, 409);
    response = await patch({ expectedRevision: 1, status: 'rejected', resolutionNote: '仕様どおり' });
    assert.equal(response.status, 200);
    let updated = (await response.json() as { task: RevisionTask }).task;
    assert.equal(updated.status, 'rejected'); assert.ok(updated.resolvedAt); assert.equal(updated.revision, 2);
    assert.equal(updated.updatedBy, 'author');
    assert.equal((await patch({ expectedRevision: 1, status: 'open' })).status, 409);
    updated = (await (await patch({ expectedRevision: 2, status: 'open' })).json() as { task: RevisionTask }).task;
    assert.equal(updated.status, 'open'); assert.equal(updated.resolvedAt, null);
    updated = (await (await patch({ expectedRevision: 3, status: 'in_progress', assignee: 'ai-session', externalRef: 'actio:t1' })).json() as { task: RevisionTask }).task;
    assert.equal(updated.assignee, 'ai-session'); assert.equal(updated.externalRef, 'actio:t1');
    updated = (await (await patch({ expectedRevision: 4, status: 'resolved', resolutionNote: 'PR #12' })).json() as { task: RevisionTask }).task;
    assert.equal(updated.status, 'resolved'); assert.ok(updated.resolvedAt); assert.equal(updated.resolutionNote, 'PR #12');
    assert.equal((await patch({ expectedRevision: 5, status: 'rejected' })).status, 409);
    // the fragment implementation state is not changed by resolving the task
    const [implementation] = sqlite.prepare('SELECT implementation_state FROM spec_fragments WHERE id=?').all(task.fragmentId);
    assert.equal(implementation!.implementation_state, 'unimplemented');
    assert.equal((await patch({ expectedRevision: 5, status: 'open', extra: 1 })).status, 400);

    // ── delete only the image ──
    response = await send('DELETE', `/projects/p/revision-tasks/${task.id}/images/s1`);
    assert.equal(response.status, 200);
    assert.deepEqual(await response.json(), { deleted: true, alreadyDeleted: false });
    const [row] = sqlite.prepare('SELECT data_base64,deleted_at FROM spec_revision_task_images WHERE task_id=?').all(task.id);
    assert.equal(row!.data_base64, ''); assert.ok(row!.deleted_at);
    assert.equal((await send('GET', `/projects/p/revision-tasks/${task.id}/images/s1`)).status, 404);
    const afterDelete = await (await send('GET', `/projects/p/revision-tasks/${task.id}`)).json() as { images: Array<{ url: string | null; deletedAt: string | null }> };
    assert.equal(afterDelete.images[0]!.url, null); assert.ok(afterDelete.images[0]!.deletedAt);
    assert.deepEqual(await (await send('DELETE', `/projects/p/revision-tasks/${task.id}/images/s1`)).json(), { deleted: true, alreadyDeleted: true });
    assert.equal((await send('DELETE', `/projects/p/revision-tasks/${task.id}/images/nope`)).status, 404);
  } finally { sqlite.close(); }
});
