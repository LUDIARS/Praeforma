import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isNativeRoute, nativeTimeoutMs } from '../native-forward.ts';

const P = '/api/projects/p1';

test('native forward 06: 会話とドメイン候補を転送する', () => {
  for (const [method, path] of [
    ['GET', '/conversations'], ['POST', '/conversations'], ['POST', '/conversations/c1/messages'], ['POST', '/conversations/c1/messages/m1/apply'],
    ['GET', '/domain-proposals'], ['POST', '/domain-proposals'],
  ] as const) assert.equal(isNativeRoute(method, P + path), true, `${method} ${path}`);
  for (const [method, path] of [
    ['GET', '/conversations/c1/messages'], ['DELETE', '/conversations'], ['POST', '/conversations/'], ['POST', '/conversations/c1'],
    ['POST', '/conversations/c1/messages/m1'], ['POST', '/conversations/c1/messages/m1/apply/x'], ['PUT', '/domain-proposals'], ['GET', '/domain-proposals/x'],
  ] as const) assert.equal(isNativeRoute(method, P + path), false, `${method} ${path}`);
});

test('native forward 06: claude を待つ経路だけ、CLI (120 秒) と Anatomia (15 秒) の合計より長く待つ', () => {
  for (const path of ['/conversations', '/conversations/c1/messages', '/domain-proposals']) assert.ok(nativeTimeoutMs('POST', P + path) > 135_000, path);
  assert.equal(nativeTimeoutMs('POST', `${P}/conversations/c1/messages/m1/apply`), 30_000);
  assert.equal(nativeTimeoutMs('GET', `${P}/domain-proposals`), 30_000);
});
