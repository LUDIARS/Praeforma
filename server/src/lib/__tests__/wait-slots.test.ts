import { test } from 'node:test';
import assert from 'node:assert/strict';
import { withWaitSlot } from '../wait-slots.ts';
import { nativeTimeoutMs } from '../native-forward.ts';

const status = (code: string) => (e: unknown) => (e as { status: number }).status === 429 && (e as Error).message === code;

test('wait slots: 4 件まで進み、5 件めは待たずに断り、終わると (失敗でも) 空く', async () => {
  const stops: (() => void)[] = [];
  const held = Array.from({ length: 4 }, () => withWaitSlot('llm', () => new Promise<void>((_, ng) => { stops.push(() => ng(new Error('stop'))); })));
  let ran = false;
  await assert.rejects(withWaitSlot('llm', async () => { ran = true; }), status('llm_busy'));
  assert.equal(ran, false);
  assert.equal(await withWaitSlot('anatomia', async () => 1), 1); // 別の枠
  for (const stop of stops) stop();
  for (const one of held) await assert.rejects(one, /stop/);
  assert.equal(await withWaitSlot('llm', async () => 2), 2);
});

test('wait slots: 同期の例外でも枠を返す', async () => {
  for (let i = 0; i < 20; i++) await assert.rejects(withWaitSlot('anatomia', () => { throw new Error('sync'); }), /sync/);
});

test('native forward: LLM を待つ口の転送は、C++ 側の打ち切り (1 回 120 秒) より長く待つ', () => {
  const p = '/api/projects/p1';
  for (const [path, atLeast] of [
    [`${p}/layouts/l/scene-editor/suggest-parts`, 120_000], [`${p}/layouts/l/scene-editor/analyze`, 120_000],
    [`${p}/ux-design/scenarios/s/analysis`, 135_000], [`${p}/ux-design/scenarios/s/canvas/image-analysis`, 120_000],
    [`${p}/spec-versions/reconstructions`, 120_000], [`${p}/manuals/generate`, 240_000],
    [`${p}/studio/ingest`, 120_000], [`${p}/conversations`, 120_000], [`${p}/domain-proposals`, 120_000],
  ] as const) assert.ok(nativeTimeoutMs('POST', path) > atLeast, path);
  assert.equal(nativeTimeoutMs('POST', `${p}/spec-versions/reconstructions/external`), 30_000);
});
