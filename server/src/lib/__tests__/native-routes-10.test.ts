// 担当10 の転送の表 (受け入れの event・評価・終了とブランチの写し)
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isNativeRoute, nativeTimeoutMs } from '../native-forward.ts';

test('受け入れの event の置き場を使う 3 本は、そろって C++ へ転送する', () => {
  for (const name of ['events', 'evaluate-events', 'finish']) {
    assert.equal(isNativeRoute('POST', `/api/projects/p1/acceptance/runs/r1/${name}`), true, name);
    assert.equal(isNativeRoute('GET', `/api/projects/p1/acceptance/runs/r1/${name}`), false, name);
    assert.equal(isNativeRoute('POST', `/api/projects/p1/acceptance/runs/r1/${name}/`), false, name);
  }
});

test('ブランチの写しの 3 経路を転送し、枝の一覧だけ長く待つ', () => {
  const base = '/api/projects/p1/branch-snapshot';
  assert.equal(isNativeRoute('GET', base), true);
  assert.equal(isNativeRoute('GET', `${base}/branches`), true);
  assert.equal(isNativeRoute('PUT', `${base}/binding`), true);
  assert.equal(isNativeRoute('GET', `${base}/binding`), false);
  assert.equal(isNativeRoute('GET', `${base}/other`), false);
  assert.equal(nativeTimeoutMs('GET', `${base}/branches`), 300_000);
  assert.equal(nativeTimeoutMs('GET', base), 30_000);
});
