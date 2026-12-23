import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isNativeRoute, nativeTimeoutMs } from '../native-forward.ts';

const P = '/api/projects/p1';

test('native forward 09: 参照資料・指摘・アセットの全経路を転送する', () => {
  for (const [method, path] of [
    ['GET', '/references'], ['POST', '/references'], ['DELETE', '/references/r1'], ['GET', '/references/r1/content'],
    ['GET', '/feedback'], ['POST', '/feedback'], ['GET', '/feedback/f1'], ['PATCH', '/feedback/f1'], ['POST', '/feedback/f1/comments'],
    ['GET', '/assets'], ['POST', '/assets'], ['PUT', '/assets/links'], ['PATCH', '/assets/a1'], ['DELETE', '/assets/a1'],
    ['POST', '/assets/a1/presign'], ['PUT', '/assets/a1/upload-stub'],
  ] as const) assert.equal(isNativeRoute(method, P + path), true, `${method} ${path}`);
});

test('native forward 09: Node に無い経路は転送しない', () => {
  for (const [method, path] of [
    ['GET', '/references/r1'], ['PATCH', '/references/r1'], ['POST', '/references/r1/content'], ['GET', '/references/'],
    ['DELETE', '/feedback/f1'], ['GET', '/feedback/f1/comments'], ['PUT', '/assets/a1'], ['GET', '/assets/a1'], ['GET', '/assets/links'],
    ['PUT', '/assets/a1/upload-stub/x'],
  ] as const) assert.equal(isNativeRoute(method, P + path), false, `${method} ${path}`);
});

test('native forward 09: 本文の取得は C++ の打ち切り (300 秒) より長く待つ', () => {
  assert.equal(nativeTimeoutMs('GET', `${P}/references/r1/content`), 310_000);
  assert.equal(nativeTimeoutMs('GET', `${P}/references`), 30_000);
});
