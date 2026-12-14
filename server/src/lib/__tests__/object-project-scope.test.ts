import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Hono } from 'hono';

process.env.PRAEFORMA_LOCAL_MODE = '1';

test('object の削除と attrs の置き換えは、URL の project に属する object だけを扱う', async () => {
  const { initLocalDb, getDb, getLocalSqlite } = await import('../../db/connection.ts');
  const { projects, projectMembers } = await import('../../db/schema/project.ts');
  const { domains } = await import('../../db/schema/domain.ts');
  const { objects } = await import('../../db/schema/object.ts');
  const { enableLocalAuth } = await import('../../middleware/require-auth.ts');
  const { makeObjectRouter } = await import('../../routes/objects.ts');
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
    await getDb().insert(domains).values({ id: 'd', projectId: 'p', name: 'Actor' });
    await getDb().insert(objects).values({ id: 'o', projectId: 'p', domainId: 'd', label: 'Hero' });
    const app = new Hono();
    app.onError((e) =>
      new Response(JSON.stringify({ error: e.message }), { status: e instanceof AppError ? e.status : 500 }),
    );
    app.route('/projects/:pid/objects', makeObjectRouter());
    const send = (method: string, path: string, body?: unknown) =>
      app.request(path, {
        method,
        headers: { 'content-type': 'application/json' },
        body: body === undefined ? undefined : JSON.stringify(body),
      });

    const put = await send('PUT', '/projects/p/objects/o/attrs', { attrs: [{ key: 'hp', value: 10 }] });
    assert.equal(put.status, 200);

    // 別 project の URL からは消せないし、attrs も置き換えられない
    assert.equal((await send('PUT', '/projects/q/objects/o/attrs', { attrs: [] })).status, 404);
    assert.equal((await send('DELETE', '/projects/q/objects/o')).status, 404);
    // 存在しない object も 404
    assert.equal((await send('DELETE', '/projects/p/objects/missing')).status, 404);
    assert.equal((await send('PUT', '/projects/p/objects/missing/attrs', { attrs: [] })).status, 404);

    const detail = (await (await send('GET', '/projects/p/objects/o')).json()) as {
      object: { label: string };
      attrs: { key: string; value: unknown }[];
    };
    assert.equal(detail.object.label, 'Hero');
    assert.deepEqual(detail.attrs.map((a) => [a.key, a.value]), [['hp', 10]]);

    // 正しい project からは消せる。消したあとは 404
    assert.equal((await send('DELETE', '/projects/p/objects/o')).status, 200);
    assert.equal((await send('GET', '/projects/p/objects/o')).status, 404);
    assert.equal((await send('DELETE', '/projects/p/objects/o')).status, 404);
    assert.equal((await send('PUT', '/projects/p/objects/o/attrs', { attrs: [] })).status, 404);
  } finally {
    sqlite.close();
  }
});
