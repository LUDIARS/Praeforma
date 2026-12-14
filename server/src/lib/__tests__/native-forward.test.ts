import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isNativeRoute, nativeQuery, parseNativeUrl, shouldForward } from '../native-forward.ts';

test('native forward: 移したルートだけを転送する', () => {
  assert.equal(isNativeRoute('GET', '/api/projects/p1/domains'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/domains/d1'), true);
  assert.equal(isNativeRoute('GET', '/api/projects/p1'), true);
  assert.equal(isNativeRoute('GET', '/api/auth/me'), true);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/domains'), true);
  assert.equal(isNativeRoute('PATCH', '/api/projects/p1/domains/d1'), true);
  assert.equal(isNativeRoute('DELETE', '/api/projects/p1/domains/d1'), true);
  assert.equal(isNativeRoute('PUT', '/api/projects/p1/domains/d1'), false);
  assert.equal(isNativeRoute('POST', '/api/projects/p1/domains/register'), false);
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
  assert.equal(isNativeRoute('GET', '/api/projects/p1/domains/'), false);
  assert.equal(isNativeRoute('GET', '/api/projects/p1/domains/d1/x'), false);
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

test('書き込みは管理イベントの送信が無効なときだけ C++ へ渡す', () => {
  assert.equal(shouldForward('GET', true), true);
  assert.equal(shouldForward('POST', false), true);
  assert.equal(shouldForward('POST', true), false);
  assert.equal(shouldForward('DELETE', true), false);
});
