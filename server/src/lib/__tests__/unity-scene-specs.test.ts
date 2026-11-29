import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Hono } from 'hono';

process.env.PRAEFORMA_LOCAL_MODE = '1';

test('Unity scene links and displayed planning material stay within the authorized project and active GUID', async () => {
  const { initLocalDb, getDb, getLocalSqlite } = await import('../../db/connection.ts');
  const { projects, projectMembers } = await import('../../db/schema/project.ts');
  const { versionBatch } = await import('../../db/spec-version-store.ts');
  const { enableLocalAuth } = await import('../../middleware/require-auth.ts');
  const { makeUnitySceneSpecRouter } = await import('../../routes/unity-scene-specs.ts');
  const { AppError } = await import('../errors.ts');
  assert.equal((await initLocalDb(':memory:')).ok, true);
  const sqlite = getLocalSqlite() as unknown as { close(): void };
  try {
    const identify = (userId: string) => enableLocalAuth({ userId, role: 'user', displayName: null, projectKey: null });
    identify('owner');
    await getDb().insert(projects).values([
      { id: 'p', name: 'One', orgId: 'org', ownerUserId: 'owner' },
      { id: 'q', name: 'Two', orgId: 'org', ownerUserId: 'owner' },
    ]);
    await getDb().insert(projectMembers).values([
      { id: 'm', projectId: 'p', userId: 'owner', role: 'owner' },
      { id: 'n', projectId: 'p', userId: 'viewer', role: 'viewer' },
    ]);
    const measurements = JSON.stringify([{
      id: 'm1', subject: '', metric: 'Clicks', unit: 'click', method: '', period: '', target: '5',
      observed: { value: 0, unit: 'click', observedAt: null, ref: 'guide' },
    }]);
    const contracts = JSON.stringify([{
      id: 'c1', subject: '', condition: 'Reach five', judgement: 'Count clicks',
      reward: { content: 'Badge', amount: 1, unit: null }, grantTiming: 'Immediately', exceptions: '',
    }]);
    await versionBatch([
      { sql: "INSERT INTO specs(id,project_id,code,title,created_by,measurements,contracts) VALUES('s','p','S-1','Click','owner',?,?)",
        args: [measurements, contracts] },
      { sql: "INSERT INTO specs(id,project_id,code,title,created_by) VALUES('x','q','S-2','Private','owner')", args: [] },
      { sql: "INSERT INTO spec_acceptance(id,spec_id,text) VALUES('a','s','Click is counted')", args: [] },
      { sql: `INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by,created_at,implementation_state)
        VALUES('f','p','Need replay','pf','1','owner',1,'unimplemented'),
        ('done','p','Earlier','pf','2','owner',1,'implemented'),
        ('private','q','Hidden','pf','1','owner',1,'unimplemented')`, args: [] },
      { sql: "INSERT INTO spec_reconstructions(id,project_id,payload,confirmed_version) VALUES('r','p','{}','0.1.0')", args: [] },
      { sql: "INSERT INTO spec_reconstruction_fragments(fragment_id,reconstruction_id) VALUES('done','r')", args: [] },
      { sql: "INSERT INTO spec_version_logs(id,project_id,version,revision,kind,payload,created_at) VALUES('log','p','0.1.0',20,'reconstruction',?,'2026-11-29')",
        args: [JSON.stringify({ changes: [{ id: 's', after: { fragmentIds: ['done', 'private'] } }] })] },
    ]);

    const app = new Hono();
    app.onError((error, c) => c.json({ error: error.message }, error instanceof AppError ? error.status as 400 : 500));
    app.route('/projects/:pid/unity-scene-specs', makeUnitySceneSpecRouter());
    const guid = '1234567890abcdef1234567890abcdef';
    const root = '/projects/p/unity-scene-specs/';
    const bind = (id: string, scenePath: string) => app.request(root + guid + '/' + id, {
      method: 'PUT', headers: { 'content-type': 'application/json' }, body: JSON.stringify({ scenePath }),
    });
    assert.equal((await bind('x', 'Assets/Level.unity')).status, 404);
    assert.equal((await bind('s', 'Assets/../Level.unity')).status, 400);
    assert.equal((await bind('s', 'Assets/Level.unity')).status, 200);
    assert.equal((await bind('s', 'Assets/Renamed.unity')).status, 200);
    identify('viewer');
    assert.equal((await bind('s', 'Assets/No.unity')).status, 403);
    assert.equal((await app.request(root + guid + '/s', { method: 'DELETE' })).status, 403);
    const response = await app.request(root + guid);
    assert.equal(response.status, 200);
    const page = await response.json() as {
      bindings: Array<{ specId: string; scenePath: string }>;
      specs: Array<{ acceptance: string[]; measurements: string[]; contracts: string[]; implementation: string[] }>;
      fragments: Array<{ id: string }>; canEdit: boolean;
    };
    assert.equal(page.canEdit, false);
    assert.deepEqual(page.bindings, [{ specId: 's', scenePath: 'Assets/Renamed.unity' }]);
    assert.equal(page.specs.length, 1);
    assert.match(page.specs[0]!.acceptance[0]!, /Click is counted/);
    assert.match(page.specs[0]!.measurements[0]!, /実測 0 click/);
    assert.match(page.specs[0]!.contracts[0]!, /Badge/);
    assert.deepEqual(page.specs[0]!.implementation, ['done implemented']);
    assert.deepEqual(page.fragments.map(({ id }) => id), ['f']);
    const other = await app.request(root + 'abcdef1234567890abcdef1234567890');
    assert.deepEqual((await other.json() as { specs: unknown[] }).specs, []);

    identify('owner');
    assert.equal((await app.request(root + guid + '/s', { method: 'DELETE' })).status, 200);
    assert.equal((await app.request(root + guid + '/s', { method: 'DELETE' })).status, 200);
    assert.deepEqual((await (await app.request(root + guid)).json() as { specs: unknown[] }).specs, []);
  } finally { sqlite.close(); }
});
