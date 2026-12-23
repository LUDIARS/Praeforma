import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isNativeRoute, nativeTimeoutMs } from '../native-forward.ts';

const P = '/api/projects/p1';

test('native forward 05: Studio と Anatomia の根拠を転送する', () => {
  for (const [method, path] of [
    ['POST', '/studio/ingest'], ['POST', '/studio/suggest'], ['POST', '/studio/anatomia-link'], ['GET', '/studio/graph'],
    ['POST', '/studio/graph/nodes'], ['PATCH', '/studio/graph/nodes/n1'], ['DELETE', '/studio/graph/nodes/n1'],
    ['POST', '/studio/graph/edges'], ['DELETE', '/studio/graph/edges/e1'],
    ['POST', '/ux-design/scenarios/s1/proposals/x/anatomia-evidence'],
  ] as const) assert.equal(isNativeRoute(method, `${P}${path}`), true, `${method} ${path}`);
  for (const [method, path] of [
    ['GET', '/studio'], ['GET', '/studio/ingest'], ['POST', '/studio/graph'], ['PATCH', '/studio/graph/edges/e1'], ['GET', '/studio/graph/nodes'],
    ['DELETE', '/studio/graph/nodes'], ['POST', '/studio/suggest/'], ['GET', '/ux-design/scenarios/s1/proposals/x/anatomia-evidence'],
  ] as const) assert.equal(isNativeRoute(method, `${P}${path}`), false, `${method} ${path}`);
});

test('native forward 05: 打ち切りは C++ 側の上限 (claude 120 秒、Anatomia 15 秒 × 回数) より長い', () => {
  assert.equal(nativeTimeoutMs('POST', `${P}/studio/ingest`), 130_000);
  assert.equal(nativeTimeoutMs('POST', `${P}/studio/suggest`), 130_000);
  assert.ok(nativeTimeoutMs('POST', `${P}/studio/anatomia-link`) > 2 * 15_000);
  assert.ok(nativeTimeoutMs('POST', `${P}/ux-design/scenarios/s1/proposals/x/anatomia-evidence`) > 3 * 15_000);
  assert.equal(nativeTimeoutMs('GET', `${P}/studio/graph`), 30_000);
});
