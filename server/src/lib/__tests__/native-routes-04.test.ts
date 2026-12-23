import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isNativeRoute, nativeOwnsBackground, nativeTimeoutMs } from '../native-forward.ts';

const base = '/api/projects/p1/notion-sync';

test('notion-sync: the four routes are forwarded, nothing else under the path', () => {
  assert.equal(isNativeRoute('GET', base), true);
  assert.equal(isNativeRoute('PUT', base), true);
  assert.equal(isNativeRoute('POST', `${base}/run`), true);
  assert.equal(isNativeRoute('POST', `${base}/retry-confirmed-absent`), true);
  assert.equal(isNativeRoute('POST', base), false);
  assert.equal(isNativeRoute('GET', `${base}/run`), false);
  assert.equal(isNativeRoute('POST', `${base}/run/`), false);
});

test('notion-sync: a run may outlast the default forward timeout', () => {
  assert.equal(nativeTimeoutMs('POST', `${base}/run`), 300_000);
  assert.equal(nativeTimeoutMs('PUT', base), 30_000);
});

test('notion-sync: only one side runs the periodic sync', () => {
  assert.equal(nativeOwnsBackground(true, 'notion-sync'), true);
  assert.equal(nativeOwnsBackground(false, 'notion-sync'), false);
});
