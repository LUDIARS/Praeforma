import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isNativeRoute, nativeOwnsBackground, nativeTimeoutMs } from '../native-forward.ts';

const P = '/api/projects/p1';

test('native-routes 08: Cc 連携と最近の出来事を C++ へ渡す', () => {
  assert.equal(isNativeRoute('GET', `${P}/cc/status`), true);
  assert.equal(isNativeRoute('POST', `${P}/cc/send`), true);
  assert.equal(isNativeRoute('POST', `${P}/cc/sync`), true);
  assert.equal(isNativeRoute('GET', `${P}/events`), true);
  assert.equal(isNativeRoute('POST', `${P}/cc/status`), false);
  assert.equal(isNativeRoute('GET', `${P}/cc/send`), false);
  assert.equal(isNativeRoute('GET', `${P}/cc`), false);
  assert.equal(isNativeRoute('POST', `${P}/events`), false);
  assert.equal(isNativeRoute('GET', `${P}/events/x`), false);
});

test('native-routes 08: Cc を待つルートは C++ の上限 (30 秒) より長く待つ', () => {
  assert.ok(nativeTimeoutMs('POST', `${P}/cc/send`) > 30_000);
  assert.ok(nativeTimeoutMs('POST', `${P}/cc/sync`) > 30_000);
  assert.equal(nativeTimeoutMs('GET', `${P}/cc/status`), 30_000);
});

test('native-routes 08: run の状態の取り込みは、転送する構成では C++ だけが行う', () => {
  assert.equal(nativeOwnsBackground(true, 'cc-sync'), true);
  assert.equal(nativeOwnsBackground(false, 'cc-sync'), false);
});
