import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createServer } from 'node:http';
import type { AddressInfo } from 'node:net';
import { Hono } from 'hono';
import { NATIVE_AREAS } from '../native-routes/index.ts';
import { isNativeRoute, nativeOwnsBackground, nativeTimeoutMs, materialChangeProject, nativeQuery, parseNativeUrl } from '../native-forward.ts';
import { startManagementEvents } from '../management-events.ts';
import { nativeForward } from '../../middleware/native-forward.ts';

test('native forward: 移したルートだけを転送する', () => {
  assert.equal(isNativeRoute('POST', '/api/projects/p1/layouts/x/scene-editor/analyze/extra'), false);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/manuals/generate/extra'), false);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/spec-versions/reconstructions/other'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/review-overlay'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/review-overlay/manifest'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/review-overlay'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/layouts/x/scene-editor'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/layouts/x/scene-editor/required-parts'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/layouts/x/scene-editor'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/layouts/x/scene-editor/suggest-parts'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/layouts/x/scene-editor/analyze'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/ux-design/definition-todos'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/ux-design/definition-todos'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/export/flow.mmd'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/export/spec.md'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/export/model.json'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/export/model.json'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/export/other'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/scene-map'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/scene-map/scenes/x/capture'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/scene-map/positions'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/scene-map/positions'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/scene-map/positions'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/domains'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/domains/d1'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1'), true);
  assert.equal(isNativeRoute('GET', '/api/auth/me'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/domains'), true);
  assert.equal(isNativeRoute('PATCH', '/api/projects/p1/domains/d1'), true);
  assert.equal(isNativeRoute('DELETE', '/api/projects/p1/domains/d1'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/domains/d1'), false);
  // UX 設計と候補の作成
  assert.equal(isNativeRoute('GET', '/api/projects/p1/ux-design/scenarios'), true);
  assert.equal(isNativeRoute('PATCH', '/api/projects/p1/ux-design/scenarios/s1'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/ux-design/scenarios/s1/canvas'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/ux-design/scenarios/s1/proposals/x/decisions'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/ux-design/scenarios/s1/analysis'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/ux-design/scenarios/s1/proposals/x/anatomia-evidence'), false);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/ux-design/scenarios/s1/canvas/image-analysis'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/ux-design/scenarios/s1/canvas/image-analysis/a1/apply'), true);
  // ドメインの定義: 保存 (Anatomia の目録を見る) だけ Node に残す
  assert.equal(isNativeRoute('GET', '/api/projects/p1/domain-definitions'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/domain-definitions/d1/business-domains/b1'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/domain-definitions/d1/requirements/s1'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/domain-definitions/d1'), false);
  // 機能マニュアル
  assert.equal(isNativeRoute('GET', '/api/projects/p1/manuals'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/manuals/sources'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/manuals/m1'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/manuals/m1'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/manuals/generate'), true);
  // 受け入れ: event buffer を使う経路は Node に残す
  assert.equal(isNativeRoute('GET', '/api/projects/p1/acceptance/summary'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/acceptance/runs'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/acceptance/runs/r1'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/acceptance/runs'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/acceptance/runs/r1/results'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/acceptance/runs/r1/events'), false);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/acceptance/runs/r1/evaluate-events'), false);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/acceptance/runs/r1/finish'), false);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/domains/register'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/spec-fragments/counts'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/spec-sprints/unassigned'), true);
  // 仕様修正タスク (ライブレビュー): C++ 版へ転送する
  assert.equal(isNativeRoute('POST', '/api/projects/p1/revision-tasks'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/revision-tasks'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/revision-tasks/t1'), true);
  assert.equal(isNativeRoute('PATCH', '/api/projects/p1/revision-tasks/t1'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/revision-tasks/t1/images/s1'), true);
  assert.equal(isNativeRoute('DELETE', '/api/projects/p1/revision-tasks/t1/images/s1'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/revision-tasks/t1/annotations/a1/apply-to-scene'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/revision-tasks/t1'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/revision-tasks/t1/images'), false);
  // 仕様の版
  assert.equal(isNativeRoute('GET', '/api/projects/p1/spec-versions'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/spec-versions/reconstructions'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/spec-versions/reconstructions/r1/confirm'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/spec-versions/reconstructions/r1/decide'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/spec-versions/releases'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/spec-versions/reconstructions'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/spec-versions/reconstructions/external'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/objects'), true);
  assert.equal(isNativeRoute('PATCH', '/api/projects/p1/objects/o1'), true);
  assert.equal(isNativeRoute('DELETE', '/api/projects/p1/objects/o1'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/objects/o1/attrs'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/objects/o1'), false);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/layouts'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/layouts/l1/objects'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/layouts/l1/cameras'), true);
  assert.equal(isNativeRoute('PATCH', '/api/projects/p1/layouts/l1/cameras/c1'), true);
  assert.equal(isNativeRoute('DELETE', '/api/projects/p1/layouts/l1/cameras/c1'), true);
  assert.equal(isNativeRoute('GET', '/api/projects'), true);
  assert.equal(isNativeRoute('POST', '/api/projects'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/specs/s1'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/specs/s1/versions'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/layouts/l1'), true);
  assert.equal(isNativeRoute('PATCH', '/api/projects/p1/layouts/l1'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/layouts/l1'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/layouts/l1/cameras'), false);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/specs'), true);
  assert.equal(isNativeRoute('PATCH', '/api/projects/p1/specs/s1'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/specs/s1/targets'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/specs/s1/acceptance'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/transitions'), true);
  assert.equal(isNativeRoute('PATCH', '/api/projects/p1/transitions/t1'), true);
  assert.equal(isNativeRoute('DELETE', '/api/projects/p1/transitions/t1'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/transitions/t1'), false);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/layouts/l1/widgets'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/domains/'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/domains/d1/x'), false);
});

test('native forward: 担当の表は名前も経路も重ならない', () => {
  assert.equal(new Set(NATIVE_AREAS.map((area) => area.area)).size, NATIVE_AREAS.length);
  const keys = NATIVE_AREAS.flatMap((area) => area.routes.map((route) => `${route.method} ${route.path.source}`));
  assert.equal(new Set(keys).size, keys.length);
  for (const area of NATIVE_AREAS) for (const route of area.routes) {
    assert.match(route.path.source, /^\^\\\/api\\\/.*\$$/, `${area.area}: ${route.path.source}`);
  }
});

test('native forward: 打ち切りは既定 30 秒、転送しなければ背景処理は Node のまま', () => {
  assert.equal(nativeTimeoutMs('GET', '/api/projects'), 30_000);
  assert.equal(nativeOwnsBackground(false, 'notion-sync'), false);
});

test('native forward: 転送先は loopback の http だけ', () => {
  assert.equal(parseNativeUrl(undefined), null);
  assert.equal(parseNativeUrl(' '), null);
  assert.equal(parseNativeUrl('http://127.0.0.1:8890'), 'http://127.0.0.1:8890');
  assert.equal(parseNativeUrl('http://localhost:8890/'), 'http://localhost:8890');
  for (const bad of ['https://127.0.0.1:8890', 'http://example.com:8890', 'http://127.0.0.1', 'http://127.0.0.1:8890/api',
    'http://u:p@127.0.0.1:8890', 'not a url']) {
    assert.throws(() => parseNativeUrl(bad), /PRAEFORMA_NATIVE_URL/, bad);
  }
});

test('native forward: クエリは最初の値だけをエンコードし直す', () => {
  assert.equal(nativeQuery({}), '');
  assert.equal(nativeQuery({ limit: '10', domain: 'a b&c' }), '?limit=10&domain=a+b%26c');
});

test('管理イベントの送信が有効でも、書き込みを C++ へ渡す (C++ が送るので Node は送らない)', async () => {
  const forwarded: string[] = [];
  const native = createServer((req, res) => {
    forwarded.push(`${req.method} ${req.url}`);
    res.writeHead(201, { 'content-type': 'application/json' });
    res.end('{}');
  });
  await new Promise<void>((resolve) => native.listen(0, '127.0.0.1', resolve));
  const sent: string[] = [];
  const stop = startManagementEvents({ CONCORDIA_URL: 'http://127.0.0.1:1' }, async (url) => { sent.push(String(url)); return new Response(null, { status: 200 }); });
  try {
    const app = new Hono();
    app.use('*', nativeForward(`http://127.0.0.1:${(native.address() as AddressInfo).port}`));
    app.all('*', (c) => c.json({ error: 'not forwarded' }, 500));
    assert.equal((await app.request('/api/projects/p1/specs', { method: 'POST', body: '{}' })).status, 201);
    assert.deepEqual(forwarded, ['POST /api/projects/p1/specs']);
    assert.deepEqual(sent, []);
  } finally {
    stop();
    await new Promise((resolve) => native.close(resolve));
  }
});

test('企画概要書の材料が変わる書き込み (specs の作成・更新・削除) だけ project を返す', () => {
  assert.equal(materialChangeProject('POST', '/api/projects/p1/specs'), 'p1');
  assert.equal(materialChangeProject('PATCH', '/api/projects/p1/specs/s1'), 'p1');
  assert.equal(materialChangeProject('DELETE', '/api/projects/p1/specs/s1'), 'p1');
  assert.equal(materialChangeProject('PUT', '/api/projects/p1/specs/s1/targets'), null);
  assert.equal(materialChangeProject('PUT', '/api/projects/p1/specs/s1/acceptance'), null);
  assert.equal(materialChangeProject('GET', '/api/projects/p1/specs/s1'), null);
  assert.equal(materialChangeProject('POST', '/api/projects/p1/domains'), null);
  assert.equal(materialChangeProject('POST', '/api/projects/p1/constraints'), 'p1');
  assert.equal(materialChangeProject('PUT', '/api/projects/p1/constraints/c1'), 'p1');
  assert.equal(materialChangeProject('DELETE', '/api/projects/p1/constraints/c1'), 'p1');
  assert.equal(materialChangeProject('GET', '/api/projects/p1/constraints'), null);
  assert.equal(materialChangeProject('PUT', '/api/projects/p1/ux-goal'), 'p1');
  assert.equal(materialChangeProject('GET', '/api/projects/p1/ux-goal'), null);
  // ビジュアルは登録では知らせず、更新・削除で知らせる (routes/project-visuals.ts)
  assert.equal(materialChangeProject('POST', '/api/projects/p1/visuals'), null);
  assert.equal(materialChangeProject('PUT', '/api/projects/p1/visuals/v1'), 'p1');
  assert.equal(materialChangeProject('DELETE', '/api/projects/p1/visuals/v1'), 'p1');
});

test('C++ で成功した specs の書き込みは、Node 版の自動更新に知らせる (失敗は知らせない)', async () => {
  const statuses = new Map([['/api/projects/p1/specs', 201], ['/api/projects/p2/specs', 409], ['/api/projects/p3/specs/s1/targets', 200]]);
  const native = createServer((req, res) => {
    res.writeHead(statuses.get(req.url ?? '') ?? 404, { 'content-type': 'application/json' });
    res.end('{}');
  });
  await new Promise<void>((resolve) => native.listen(0, '127.0.0.1', resolve));
  try {
    const origin = `http://127.0.0.1:${(native.address() as AddressInfo).port}`;
    const changed: string[] = [];
    const app = new Hono();
    app.use('*', nativeForward(origin, (projectId) => changed.push(projectId)));
    app.all('*', (c) => c.json({ error: 'not forwarded' }, 500));
    const post = (path: string, method = 'POST') => app.request(path, { method, headers: { 'content-type': 'application/json' }, body: '{}' });
    assert.equal((await post('/api/projects/p1/specs')).status, 201);
    assert.equal((await post('/api/projects/p2/specs')).status, 409);
    assert.equal((await post('/api/projects/p3/specs/s1/targets', 'PUT')).status, 200);
    assert.deepEqual(changed, ['p1']);
  } finally {
    await new Promise((resolve) => native.close(resolve));
  }
});

test('仕様修正タスクの画像は、C++ が付けた nosniff と CSP をそのまま返し、本文の生のバイト列を渡す', async () => {
  const received: Buffer[] = [];
  const native = createServer((req, res) => {
    const chunks: Buffer[] = [];
    req.on('data', (chunk: Buffer) => chunks.push(chunk));
    req.on('end', () => {
      received.push(Buffer.concat(chunks));
      res.writeHead(200, { 'content-type': 'image/png', 'x-content-type-options': 'nosniff',
        'content-security-policy': "default-src 'none'; sandbox", 'x-other': '1' });
      res.end(Buffer.from([0x89, 0x50]));
    });
  });
  await new Promise<void>((resolve) => native.listen(0, '127.0.0.1', resolve));
  try {
    const origin = `http://127.0.0.1:${(native.address() as AddressInfo).port}`;
    const app = new Hono();
    app.use('*', nativeForward(origin));
    app.all('*', (c) => c.json({ error: 'not forwarded' }, 500));
    const image = await app.request('/api/projects/p1/revision-tasks/t1/images/s1');
    assert.equal(image.status, 200);
    assert.equal(image.headers.get('content-type'), 'image/png');
    assert.equal(image.headers.get('x-content-type-options'), 'nosniff');
    assert.equal(image.headers.get('content-security-policy'), "default-src 'none'; sandbox");
    assert.equal(image.headers.get('x-other'), null);
    assert.deepEqual([...new Uint8Array(await image.arrayBuffer())], [0x89, 0x50]);
    // PF-LR-1 のハッシュは受け取った生のバイト列で取るので、転送で作り直さない
    const raw = Buffer.from('{ "a" :1 }\n', 'utf8');
    await app.request('/api/projects/p1/revision-tasks', { method: 'POST', headers: { 'content-type': 'application/json' }, body: raw });
    assert.deepEqual(received.at(-1), raw);
  } finally {
    await new Promise((resolve) => native.close(resolve));
  }
});

test('sceneWritesForwarded: "シーンに反映" is refused only while scene writes go to the C++ server (live-review §6)', async () => {
  const { sceneWritesForwarded } = await import('../native-forward.ts');
  assert.equal(sceneWritesForwarded(true, false), true);
  // without forwarding (SQLite / no PRAEFORMA_NATIVE_URL) Node writes the scene
  assert.equal(sceneWritesForwarded(false, false), false);
  // the C++ server sends management events too, so they do not keep scene writes on Node
  assert.equal(sceneWritesForwarded(true, true), true);
});
