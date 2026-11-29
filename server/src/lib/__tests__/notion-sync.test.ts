import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Hono } from 'hono';
import { boardId, fakeNotion, humanId, textEntry } from './notion-board-fixture.ts';

process.env.PRAEFORMA_LOCAL_MODE = '1';
const token = 'mock-notion-token';
const project = '/projects/p/notion-sync';
const team = { select: { name: 'Test' } };

async function fixture(send: typeof fetch, secret = token, now = Date.now) {
  const { initLocalDb, getDb, getLocalSqlite } = await import('../../db/connection.ts');
  const { projects, projectMembers } = await import('../../db/schema/project.ts');
  const { NotionSync } = await import('../notion-sync.ts');
  const { makeNotionSyncRouter } = await import('../../routes/notion-sync.ts');
  const { AppError } = await import('../errors.ts');
  const { enableLocalAuth } = await import('../../middleware/require-auth.ts');
  const { versionRows, versionBatch } = await import('../../db/spec-version-store.ts');
  assert.equal((await initLocalDb(':memory:')).ok, true);
  const sqlite = getLocalSqlite() as unknown as { close(): void };
  const identify = (userId: string) => enableLocalAuth({ userId, role: 'user', displayName: null, projectKey: null });
  identify('planner');
  await getDb().insert(projects).values({ id: 'p', name: 'Test', orgId: 'test', ownerUserId: 'planner' });
  await getDb().insert(projectMembers).values([
    { id: 'm', projectId: 'p', userId: 'planner', role: 'planner' },
    { id: 'n', projectId: 'p', userId: 'viewer', role: 'viewer' },
  ]);
  const makeApp = () => {
    const app = new Hono();
    app.onError((error, c) => {
      if (!(error instanceof AppError)) throw error;
      return c.json(error.toJSON(), error.status as 400);
    });
    app.route('/projects/:pid/notion-sync', makeNotionSyncRouter(new NotionSync(new URL('https://pf.example'), secret, 0, send, now)));
    return app;
  };
  let app = makeApp();
  const call = (method: string, path: string, body?: unknown) => app.request(project + path, {
    method, ...(body === undefined ? {} : { headers: { 'content-type': 'application/json' }, body: JSON.stringify(body) }),
  });
  const configured = await call('PUT', '', { dataSourceId: 'collection://' + boardId, team: 'Test', autoSync: false });
  assert.equal(configured.status, 200);
  return { call, sqlite, identify, versionRows, versionBatch, reopen: () => { app = makeApp(); } };
}

test('Notion preserves the raw text, reuses a version, records corrections, and ignores Pf-marked cards', async () => {
  const notion = fakeNotion();
  const rawTitle = '  仕様案 ';
  const human = notion.add(humanId, { 'チーム': team, '概要': { title: [textEntry(rawTitle)] } });
  notion.blocks.set(human.id, [{ type: 'paragraph', paragraph: { rich_text: [textEntry('原文\n2 回')] } }]);
  notion.add('00000000-0000-4000-8000-000000000002', {
    'チーム': team, '概要': { title: [textEntry('Echo')] },
    '出典': { url: 'https://pf.example/projects/p?pfEntity=spec%3As1' },
  });
  const f = await fixture(notion.send);
  try {
    const run = () => f.call('POST', '/run');
    assert.equal((await run()).status, 200);
    assert.equal((await run()).status, 200);
    let history = await f.versionRows('SELECT id,source,source_event_id,content FROM spec_fragments ORDER BY created_at');
    assert.equal(history.length, 1);
    assert.equal(history[0]?.source, 'notion');
    assert.equal(history[0]?.content, rawTitle + '\n原文\n2 回');
    assert.match(String(history[0]?.source_event_id), /^notion:[\da-f]{64}$/);
    const original = history[0]?.id;

    human.last_edited_time = '2026-11-29T00:01:00.000Z';
    assert.equal((await run()).status, 200);
    notion.blocks.set(human.id, [{ type: 'paragraph', paragraph: { rich_text: [textEntry('原文\n3 回')] } }]);
    human.last_edited_time = '2026-11-29T00:02:00.000Z';
    assert.equal((await run()).status, 200);
    history = await f.versionRows('SELECT id,content FROM spec_fragments WHERE id<>?', [String(original)]);
    assert.equal(history.length, 1);
    assert.equal(history[0]?.content, rawTitle + '\n原文\n3 回');
    assert.deepEqual(await f.versionRows('SELECT fragment_id,corrects_fragment_id FROM notion_fragment_versions ORDER BY edited_at'), [
      { fragment_id: original, corrects_fragment_id: null }, { fragment_id: original, corrects_fragment_id: null },
      { fragment_id: history[0]?.id, corrects_fragment_id: original },
    ]);
    await f.versionBatch([
      { sql: "INSERT INTO spec_reconstructions(id,project_id,payload,confirmed_version) VALUES('r','p','{}','0.1.0')", args: [] },
      { sql: "INSERT INTO spec_reconstruction_fragments(fragment_id,reconstruction_id,disposition,reason) VALUES(?,'r','rejected','別案を採用')",
        args: [String(history[0]?.id)] },
    ]);
    assert.equal((await run()).status, 200);
    assert.equal((await run()).status, 200);
    assert.match(JSON.stringify(notion.comments.get(human.id)), /棄却.*別案を採用/);
    assert.equal(notion.comments.get(human.id)?.length, 1);
  } finally { f.sqlite.close(); }
});

async function seedSpec(f: Awaited<ReturnType<typeof fixture>>) {
  await f.versionBatch([
    { sql: "INSERT INTO specs(id,project_id,code,title,created_by) VALUES('s1','p','S-1','元仕様','planner')", args: [] },
    { sql: "INSERT INTO spec_sprints(id,project_id,title,goal,created_by,created_at) VALUES('t1','p','計画','到達目標','planner','2026-11-29')", args: [] },
    { sql: "INSERT INTO spec_acceptance(id,spec_id,text) VALUES('a1','s1','クリックで加点する')", args: [] },
  ]);
}

test('outbox reconciles a committed request after 500 and preserves human-owned data', async () => {
  const notion = fakeNotion();
  const f = await fixture(notion.send);
  try {
    await seedSpec(f);
    notion.failCreate(500, true);
    assert.equal((await f.call('POST', '/run')).status, 502);
    assert.equal(notion.creates, 1);
    const first = [...notion.pages.values()][0]!;
    f.reopen();
    notion.failCreate(0, false);
    assert.equal((await f.call('POST', '/run')).status, 200);
    assert.equal((await f.call('POST', '/run')).status, 200);
    assert.equal(notion.creates, 2);
    assert.equal(notion.pages.size, 2);
    assert.match(JSON.stringify(notion.blocks.get(first.id)), /クリックで加点する/);
    assert.match(JSON.stringify(notion.blocks.get(first.id)), /実装状態.*unverified/);
    first.properties['担当者'] = { people: [{ id: 'human' }] };
    first.properties['期日'] = { date: { start: '2026-12-01' } };
    first.properties['進捗'] = { status: { name: '進行中' } };
    first.properties['優先度'] = { select: { name: 'A' } };
    first.properties['タグ'] = { multi_select: [{ id: 'notion-tag', name: '機能' }] };
    notion.blocks.get(first.id)?.push({ id: 'human-block', type: 'paragraph', paragraph: { rich_text: [textEntry('人の追記')] } });
    await f.versionBatch([{ sql: "UPDATE specs SET title='新版',version=2 WHERE id='s1'", args: [] }]);
    assert.equal((await f.call('POST', '/run')).status, 200);
    assert.equal(notion.creates, 2);
    assert.match(JSON.stringify(first.properties['概要']), /新版/);
    const update = notion.patches.at(-1)!;
    assert.deepEqual(Object.keys(update).sort(), ['概要', 'タグ', '出典'].sort());
    assert.deepEqual(update['タグ'], { multi_select: [{ id: 'notion-tag' }, { name: '設計' }] });
    assert.deepEqual(first.properties['担当者'], { people: [{ id: 'human' }] });
    assert.deepEqual(first.properties['期日'], { date: { start: '2026-12-01' } });
    assert.deepEqual(first.properties['進捗'], { status: { name: '進行中' } });
    assert.deepEqual(first.properties['優先度'], { select: { name: 'A' } });
    assert.match(JSON.stringify(notion.blocks.get(first.id)), /人の追記/);
  } finally { f.sqlite.close(); }
});

test('unconfirmed missing create remains held until the authorized absence confirmation', async () => {
  const notion = fakeNotion();
  const f = await fixture(notion.send);
  try {
    await seedSpec(f);
    notion.failCreate(500, false);
    assert.equal((await f.call('POST', '/run')).status, 502);
    notion.failCreate(0, false);
    assert.equal((await f.call('POST', '/run')).status, 200);
    assert.equal(notion.creates, 2); // The sprint succeeded, the spec is held.
    assert.equal((await (await f.call('GET', '')).json() as { lastStatus: string }).lastStatus, 'notion_delivery_held');
    f.identify('viewer');
    assert.equal((await f.call('POST', '/retry-confirmed-absent', { kind: 'spec', entityId: 's1', confirmedAbsent: true })).status, 403);
    f.identify('planner');
    assert.equal((await f.call('POST', '/retry-confirmed-absent', { kind: 'spec', entityId: 's1', confirmedAbsent: true })).status, 200);
    assert.equal((await f.call('POST', '/run')).status, 200);
    assert.equal(notion.creates, 3);
  } finally { f.sqlite.close(); }
});

test('missing token, upstream rejection, and persisted Retry-After are observable', async () => {
  const notion = fakeNotion();
  const missing = await fixture(notion.send, '');
  try {
    const response = await missing.call('POST', '/run');
    assert.equal(response.status, 409);
    assert.match(await response.text(), /notion_token_unconfigured/);
    assert.equal(notion.calls, 0);
  } finally { missing.sqlite.close(); }

  let now = Date.now();
  const f = await fixture(notion.send, token, () => now);
  try {
    notion.failQuery(403);
    const rejected = await f.call('POST', '/run');
    assert.equal(rejected.status, 502);
    assert.deepEqual(await rejected.json(), { error: 'notion_rejected', detail: { status: 403 } });
    notion.failQuery(429);
    const limited = await f.call('POST', '/run');
    assert.equal(limited.status, 429);
    assert.equal((await limited.json() as { detail: { retryAt: string } }).detail.retryAt, new Date(now + 10000).toISOString());
    const calls = notion.calls;
    f.reopen();
    notion.failQuery(0);
    assert.equal((await f.call('POST', '/run')).status, 429);
    assert.equal(notion.calls, calls);
    now += 10000;
    assert.equal((await f.call('POST', '/run')).status, 200);
    assert.equal(notion.calls, calls + 1);
  } finally { f.sqlite.close(); }
});
