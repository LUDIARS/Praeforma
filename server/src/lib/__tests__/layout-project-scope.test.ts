import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Hono } from 'hono';

process.env.PRAEFORMA_LOCAL_MODE = '1';

test('layout の詳細・更新・削除・配置・カメラは、URL の project に属する layout だけを扱う', async () => {
  const { initLocalDb, getDb, getLocalSqlite } = await import('../../db/connection.ts');
  const { projects, projectMembers } = await import('../../db/schema/project.ts');
  const { layouts } = await import('../../db/schema/layout.ts');
  const { enableLocalAuth } = await import('../../middleware/require-auth.ts');
  const { makeLayoutRouter } = await import('../../routes/layouts.ts');
  const { AppError } = await import('../errors.ts');
  const state = await initLocalDb(':memory:');
  assert.equal(state.ok, true, state.error ?? undefined);
  const sqlite = getLocalSqlite() as unknown as { close(): void };
  try {
    enableLocalAuth({ userId: 'author', displayName: null, role: 'user', projectKey: null });
    await getDb().insert(projects).values([
      { id: 'p', name: 'One', orgId: 'test', ownerUserId: 'author' },
      { id: 'q', name: 'Two', orgId: 'test', ownerUserId: 'author' },
    ]);
    await getDb().insert(projectMembers).values([
      { id: 'a', projectId: 'p', userId: 'author', role: 'owner' },
      { id: 'b', projectId: 'q', userId: 'author', role: 'owner' },
    ]);
    await getDb().insert(layouts).values({ id: 'scene', projectId: 'p', name: 'Menu', kind: 'ui-2d' });
    const app = new Hono();
    app.onError((e) =>
      new Response(JSON.stringify({ error: e.message }), { status: e instanceof AppError ? e.status : 500 }),
    );
    app.route('/projects/:pid/layouts', makeLayoutRouter());
    const send = (method: string, path: string, body?: unknown) =>
      app.request(path, {
        method,
        headers: { 'content-type': 'application/json' },
        body: body === undefined ? undefined : JSON.stringify(body),
      });

    // 正しい project: 詳細が引け、個人用モードでも cameras を返す
    const own = await send('GET', '/projects/p/layouts/scene');
    assert.equal(own.status, 200);
    const detail = (await own.json()) as { layout: { id: string }; cameras: unknown[] };
    assert.equal(detail.layout.id, 'scene');
    assert.deepEqual(detail.cameras, []);

    // カメラの作成・更新 (個人用モードの cameras 表)
    const created = await send('POST', '/projects/p/layouts/scene/cameras', { name: 'main' });
    assert.equal(created.status, 201);
    const camera = ((await created.json()) as { camera: { id: string; position: number[]; is_default?: boolean } })
      .camera;
    assert.deepEqual(camera.position, [0, 5, -10]);
    assert.equal((await send('PATCH', `/projects/p/layouts/scene/cameras/${camera.id}`, { fov: 45 })).status, 200);

    // 別 project の URL からは、同じ layout も見えないし変えられない
    assert.equal((await send('GET', '/projects/q/layouts/scene')).status, 404);
    assert.equal((await send('PATCH', '/projects/q/layouts/scene', { name: 'Hijack' })).status, 404);
    assert.equal((await send('PUT', '/projects/q/layouts/scene/objects', { items: [] })).status, 404);
    assert.equal((await send('POST', '/projects/q/layouts/scene/cameras', { name: 'other' })).status, 404);
    assert.equal((await send('PATCH', `/projects/q/layouts/scene/cameras/${camera.id}`, { fov: 10 })).status, 404);
    assert.equal((await send('DELETE', `/projects/q/layouts/scene/cameras/${camera.id}`)).status, 404);
    assert.equal((await send('DELETE', '/projects/q/layouts/scene')).status, 404);

    // カメラは URL の layout に属するものだけを扱う
    await getDb().insert(layouts).values({ id: 'other', projectId: 'p', name: 'Other', kind: 'ui-2d' });
    assert.equal((await send('PATCH', `/projects/p/layouts/other/cameras/${camera.id}`, { fov: 10 })).status, 404);
    await send('DELETE', `/projects/p/layouts/other/cameras/${camera.id}`);

    const after = (await (await send('GET', '/projects/p/layouts/scene')).json()) as {
      layout: { name: string; deleted_at?: unknown; deletedAt?: unknown };
      cameras: { id: string; fov: number }[];
    };
    assert.equal(after.layout.name, 'Menu');
    assert.equal(after.layout.deletedAt ?? after.layout.deleted_at ?? null, null);
    assert.equal(after.cameras.length, 1);
    assert.equal(after.cameras[0]!.fov, 45);
  } finally {
    sqlite.close();
  }
});
