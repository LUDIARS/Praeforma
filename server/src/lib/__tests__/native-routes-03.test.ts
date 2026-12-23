// 企画概要書のルートと自動更新を C++ が受け持つ (native-routes/03-concept-sheets.ts)
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isNativeRoute, nativeOwnsBackground, nativeTimeoutMs } from '../native-forward.ts';

const base = '/api/projects/p1/concept-sheets';

test('native routes 03: 企画概要書の 7 経路を転送する', () => {
  for (const [method, path] of [['GET', ''], ['GET', '/generation'], ['GET', '/s1'], ['GET', '/s1/versions/2'], ['POST', '/generate'], ['PUT', '/s1/auto-update'], ['DELETE', '/s1']]) {
    assert.equal(isNativeRoute(method!, `${base}${path}`), true, `${method} ${path}`);
  }
  for (const [method, path] of [['POST', ''], ['POST', '/s1'], ['POST', '/generate/'], ['PUT', '/s1'], ['PUT', '/s1/auto-update/x'], ['GET', '/s1/versions'], ['GET', '/s1/versions/2/x'], ['DELETE', ''], ['GET', 'x']]) {
    assert.equal(isNativeRoute(method!, `${base}${path}`), false, `${method} ${path}`);
  }
});

test('native routes 03: 生成は受け付けてすぐ返るので打ち切りは既定のまま、自動更新は C++ が受け持つ', () => {
  assert.equal(nativeTimeoutMs('POST', `${base}/generate`), 30_000);
  assert.equal(nativeOwnsBackground(true, 'concept-sheet-auto-update'), true);
  assert.equal(nativeOwnsBackground(false, 'concept-sheet-auto-update'), false);
});
