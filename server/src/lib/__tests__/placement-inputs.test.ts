import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Hono } from 'hono';
import { placementInputs } from '../../../../web/src/lib/placement-inputs.ts';

interface Row { id: string; objectId: string; position: number[]; rotation: number[]; scale: number[]; lockTransform: boolean; ordinal: number }

process.env.PRAEFORMA_LOCAL_MODE = '1';

test('旧エディタ: 読んだ配置をそのまま保存し直せて、画面が扱わない値も残る', async () => {
  const { initLocalDb, getDb, getLocalSqlite } = await import('../../db/connection.ts');
  const { projects, projectMembers } = await import('../../db/schema/project.ts');
  const { domains } = await import('../../db/schema/domain.ts');
  const { objects } = await import('../../db/schema/object.ts');
  const { layouts } = await import('../../db/schema/layout.ts');
  const { enableLocalAuth } = await import('../../middleware/require-auth.ts');
  const { makeLayoutRouter } = await import('../../routes/layouts.ts');
  assert.equal((await initLocalDb(':memory:')).ok, true);
  const sqlite = getLocalSqlite() as unknown as { close(): void };
  try {
    enableLocalAuth({ userId: 'author', displayName: null, role: 'user', projectKey: null });
    await getDb().insert(projects).values({ id: 'p', name: 'One', orgId: 'test', ownerUserId: 'author' });
    await getDb().insert(projectMembers).values({ id: 'a', projectId: 'p', userId: 'author', role: 'owner' });
    await getDb().insert(domains).values({ id: 'd', projectId: 'p', name: 'Core' });
    await getDb().insert(objects).values([{ id: 'o1', projectId: 'p', domainId: 'd', label: 'A' }, { id: 'o2', projectId: 'p', domainId: 'd', label: 'B' }]);
    await getDb().insert(layouts).values({ id: 'scene', projectId: 'p', name: 'Menu', kind: 'world-3d' });
    const app = new Hono();
    app.route('/projects/:pid/layouts', makeLayoutRouter());
    const put = (items: unknown) => app.request('/projects/p/layouts/scene/objects',
      { method: 'PUT', headers: { 'content-type': 'application/json' }, body: JSON.stringify({ items }) });
    const read = async (): Promise<Row[]> =>
      ((await (await app.request('/projects/p/layouts/scene')).json()) as { layout_objects: Row[] }).layout_objects;

    assert.equal((await put([{ object_id: 'o1', position: [1, 2, 3], rotation: [0, 90, 0], scale: [1, 2, 4], lock_transform: true }])).status, 200);
    const before = await read();
    const row = before[0]!;
    // 画面と同じに読む (LayoutEditorPage)
    const edited = before.map((p) => ({ id: p.id, objectId: p.objectId, x: p.position[0]!, y: p.position[1]!, sx: p.scale[0]!, sy: p.scale[1]!, lock: p.lockTransform }));
    assert.equal(edited[0]!.lock, true);
    edited[0]!.x = 10;
    const added = { id: 'tmp_1', objectId: 'o2', x: 5, y: 6, sx: 1, sy: 1, lock: false };
    const saved = await put(placementInputs([...edited, added], before));
    assert.equal(saved.status, 200, await saved.clone().text());
    const after = await read();
    assert.equal(after.length, 2);
    assert.equal(after[0]!.id, row.id);
    assert.deepEqual([after[0]!.position, after[0]!.rotation, after[0]!.scale, after[0]!.lockTransform], [[10, 2, 3], [0, 90, 0], [1, 2, 4], true]);
    assert.deepEqual([after[1]!.objectId, after[1]!.position, after[1]!.ordinal], ['o2', [5, 6, 0], 1]);
  } finally {
    sqlite.close();
  }
});
