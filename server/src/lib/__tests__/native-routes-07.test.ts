import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isNativeRoute } from '../native-forward.ts';

const P = '/api/projects/p1';

test('native routes 07: Anatomia 突合・定義の保存・Unity のシーン要件を転送する', () => {
  for (const [method, path] of [
    ['GET', '/anatomia/domains'],
    ['GET', '/anatomia/scene-proposals'],
    ['POST', '/anatomia/match'],
    ['PUT', '/domain-definitions/d1'],
    ['GET', '/unity-scene-specs/0123456789abcdef0123456789abcdef'],
    ['PUT', '/unity-scene-specs/0123456789abcdef0123456789abcdef/s1'],
    ['DELETE', '/unity-scene-specs/0123456789abcdef0123456789abcdef/s1'],
  ] as const) assert.equal(isNativeRoute(method, P + path), true, `${method} ${path}`);
});

test('native routes 07: Node 版に無いメソッドとパスは転送しない', () => {
  for (const [method, path] of [
    ['POST', '/anatomia/domains'],
    ['GET', '/anatomia/match'],
    ['GET', '/anatomia'],
    ['GET', '/anatomia/domains/'],
    ['PATCH', '/domain-definitions/d1'],
    ['GET', '/domain-definitions/d1'],
    ['GET', '/unity-scene-specs'],
    ['PUT', '/unity-scene-specs/g'],
    ['GET', '/unity-scene-specs/g/s1'],
    ['DELETE', '/unity-scene-specs/g/s1/extra'],
  ] as const) assert.equal(isNativeRoute(method, P + path), false, `${method} ${path}`);
});
