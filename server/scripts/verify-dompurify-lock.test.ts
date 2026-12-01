import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { verifyDompurifyLockUpdate } from './verify-dompurify-lock.ts';

const after = JSON.parse(readFileSync(new URL('../../package-lock.json', import.meta.url), 'utf8'));
const before = structuredClone(after);
Object.assign(before.packages['node_modules/dompurify'], {
  version: '3.4.17',
  resolved: 'https://registry.npmjs.org/dompurify/-/dompurify-3.4.17.tgz',
  integrity: 'sha512-B/pSlYVHQ58kqISD/yDjuJ1yfzI34m1gF4lAod2bwSRhiN4K5Cl3H8Af7hqB2PmTL911tdEudnnXn5FnhRoz0w==',
});

test('only the approved DOMPurify 3.4.18 lock metadata changes', () => {
  assert.equal(verifyDompurifyLockUpdate(before, after), true);
  assert.equal(before.packages['node_modules/dompurify'].version, '3.4.17');
  assert.equal(after.packages['node_modules/mermaid'].dependencies.dompurify, '^3.3.3');
});

test('rejects the previous version, other lock changes, and mismatched metadata', () => {
  assert.equal(verifyDompurifyLockUpdate(before, before), false);
  const unrelated = structuredClone(after);
  unrelated.packages['node_modules/mermaid'].version = '99.0.0';
  assert.equal(verifyDompurifyLockUpdate(before, unrelated), false);
  const changedRange = structuredClone(after);
  changedRange.packages['node_modules/mermaid'].dependencies.dompurify = '^3.4.18';
  assert.equal(verifyDompurifyLockUpdate(before, changedRange), false);
  assert.equal(verifyDompurifyLockUpdate(changedRange, changedRange), false);
  const badResolved = structuredClone(after);
  badResolved.packages['node_modules/dompurify'].resolved = before.packages['node_modules/dompurify'].resolved;
  assert.equal(verifyDompurifyLockUpdate(before, badResolved), false);
  const badIntegrity = structuredClone(after);
  badIntegrity.packages['node_modules/dompurify'].integrity = 'invalid';
  assert.equal(verifyDompurifyLockUpdate(before, badIntegrity), false);
});
