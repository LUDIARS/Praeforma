import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isNativeRoute, nativeTimeoutMs } from '../native-forward.ts';

test('native routes 01: projects / members の書き込みを転送する', () => {
  const P = '/api/projects/p1';
  for (const [method, path] of [['POST', '/api/projects'], ['PATCH', P], ['DELETE', P], ['POST', `${P}/members`], ['PATCH', `${P}/members/m1`], ['DELETE', `${P}/members/m1`]] as const) {
    assert.equal(isNativeRoute(method, path), true, `${method} ${path}`);
    assert.equal(nativeTimeoutMs(method, path), 30_000);
    assert.equal(isNativeRoute(method, `${path}/`), false, `${method} ${path}/`);
    assert.equal(isNativeRoute(method, `${path}/x/y`), false, `${method} ${path}/x/y`);
  }
  // Node 版に無いメソッドは転送しない (404 は Node が答える)
  assert.equal(isNativeRoute('PUT', '/api/projects'), false);
  assert.equal(isNativeRoute('PUT', P), false);
  assert.equal(isNativeRoute('GET', `${P}/members/m1`), false);
  assert.equal(isNativeRoute('PUT', `${P}/members/m1`), false);
});
