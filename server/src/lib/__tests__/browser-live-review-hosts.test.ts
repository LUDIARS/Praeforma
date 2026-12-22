import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  createDomLayoutHost, createInputCaptureController, createPauseControl, createSender, bridgeFeatures, createErgoWasmHost, ERGO_BRIDGE, dragRect, snapAnchor,
} from '../../../../libraries/browser-live-review/core.mjs';
import type { Boundary, OutboxEntry, OutboxStore, SendResult } from '../../../../libraries/browser-live-review/core.mjs';
import { bridgeJsonStep, captureStep, composeTransform, inputCaptureMode, layoutResultFromBridge } from '../browser-live-review.ts';
import { FakeElement, fakeErgoModule } from './browser-live-review-fixture.ts';

// ── createDomLayoutHost (§17.6) ─────────────────────────────────────────────

function layoutFixture(inline: Record<string, string>, computedTransform = 'none') {
  const element = new FakeElement('DIV', { id: 'hp' }, inline);
  element.box = { left: 100, top: 50, width: 200, height: 40 };
  const host = createDomLayoutHost({ getComputedStyle: () => ({ transform: computedTransform, width: '200px', height: '40px' }) });
  const boundary = { rect: { x: 100, y: 50, width: 200, height: 40 }, target: { kind: 'dom', id: 'hp' }, element } as unknown as Boundary;
  return { element, host, boundary };
}

test('C-38 composeTransform: the original transform stays first, translate() is appended', () => {
  assert.equal(composeTransform('rotate(5deg) scale(2)', 10, -4), 'rotate(5deg) scale(2) translate(10px, -4px)');
  assert.equal(composeTransform('none', 1.234, 0), 'translate(1.23px, 0px)');
  assert.equal(composeTransform('', 0, 0), 'translate(0px, 0px)');
});

test('§17.6 createDomLayoutHost: keeps the original transform and restores every inline value on revert', () => {
  const { element, host, boundary } = layoutFixture({ transform: 'rotate(5deg)', width: '50%' });
  assert.equal(host.editable(boundary), true);
  const applied = host.apply(boundary, { x: 130, y: 40, width: 200, height: 40 });
  assert.deepEqual(applied, { unit: 'css-px', rect: [130, 40, 200, 40] });
  assert.equal(element.style.getPropertyValue('transform'), 'rotate(5deg) translate(30px, -10px)');
  assert.equal(element.style.getPropertyValue('width'), '50%', 'width is untouched when the size does not change');
  host.apply(boundary, { x: 100, y: 50, width: 300, height: 80 });
  assert.equal(element.style.getPropertyValue('transform'), 'rotate(5deg) translate(0px, 0px)', 'later moves are measured from the first position');
  assert.equal(element.style.getPropertyValue('width'), '300px');
  assert.equal(element.style.getPropertyValue('height'), '80px');
  host.apply(boundary, { x: 100, y: 50, width: 200, height: 80 });
  assert.equal(element.style.getPropertyValue('width'), '50%', 'returning to the original width restores the inline value');
  host.revert(boundary);
  assert.equal(element.style.getPropertyValue('transform'), 'rotate(5deg)');
  assert.equal(element.style.getPropertyValue('width'), '50%');
  assert.equal(element.style.has('height'), false, 'a value that was not inline is removed again');
});

test('§17.6 createDomLayoutHost: a stylesheet transform is kept (inline was empty) and removed on revert', () => {
  const { element, host, boundary } = layoutFixture({}, 'matrix(1, 0, 0, 1, 5, 0)');
  host.apply(boundary, { x: 110, y: 50, width: 200, height: 40 });
  assert.equal(element.style.getPropertyValue('transform'), 'matrix(1, 0, 0, 1, 5, 0) translate(10px, 0px)');
  host.revert('hp');
  assert.equal(element.style.has('transform'), false);
});

test('createDomLayoutHost: refuses parts without an id or an element, and empty sizes', () => {
  const { host, boundary } = layoutFixture({});
  assert.equal(host.editable({ ...boundary, target: { kind: 'dom' } }), false);
  assert.equal(host.editable({ ...boundary, element: undefined }), false);
  assert.equal(host.apply(boundary, { x: 0, y: 0, width: 0, height: 10 }), null);
});

// ── setInputCapture (§5.4・§5.5・§17.6) ─────────────────────────────────────

test('C-39 inputCaptureMode: all in the redline mode or with a focused note, pointer over the toolbar', () => {
  assert.equal(inputCaptureMode({ redline: true, noteFocused: false, overToolbar: false }), 'all');
  assert.equal(inputCaptureMode({ redline: false, noteFocused: true, overToolbar: false }), 'all');
  assert.equal(inputCaptureMode({ redline: true, noteFocused: false, overToolbar: true }), 'all');
  assert.equal(inputCaptureMode({ redline: false, noteFocused: false, overToolbar: true }), 'pointer');
  assert.equal(inputCaptureMode({ redline: false, noteFocused: false, overToolbar: false }), 'none');
});

test('§17.6 setInputCapture: called when entering / leaving the redline mode and on note focus, only on changes', () => {
  const calls: string[] = [];
  const controller = createInputCaptureController((mode) => calls.push(mode));
  controller.update({ overToolbar: true });
  controller.update({ redline: true });
  controller.update({ noteFocused: true });
  controller.update({ noteFocused: false });
  controller.update({ redline: false });
  controller.update({ overToolbar: false });
  controller.update({ noteFocused: true });
  controller.update({ noteFocused: false });
  assert.deepEqual(calls, ['pointer', 'all', 'pointer', 'none', 'all', 'none']);
  controller.update({ redline: true });
  controller.reset();
  assert.deepEqual(calls.slice(-2), ['all', 'none'], 'destroy returns the host to none');
  assert.doesNotThrow(() => createInputCaptureController(() => { throw new Error('host failure'); }).update({ redline: true }));
  assert.equal(createInputCaptureController(undefined).update({ redline: true }), 'all');
});

// ── pause requests (EG-LR-1) ────────────────────────────────────────────────

test('EG-LR-1: the library releases only its own pause requests', () => {
  const log: string[] = [];
  let hostPaused = false;
  const pause = createPauseControl({ pause: () => { log.push('pause'); hostPaused = true; }, resume: () => { log.push('resume'); hostPaused = false; }, isPaused: () => hostPaused });
  assert.equal(pause.acquire('user'), true);
  pause.acquire('redline');
  pause.release('redline');
  assert.equal(pause.paused, true, 'leaving the redline mode keeps the user pause');
  pause.release('user');
  assert.deepEqual(log, ['pause', 'resume']);
  hostPaused = true;
  assert.equal(pause.pausedByOther, true);
  pause.release('user');
  assert.deepEqual(log, ['pause', 'resume'], 'a pause taken by someone else is not released');
  const epoch = pause.epoch;
  hostPaused = false;
  pause.acquire('user');
  assert.equal(pause.epoch, epoch + 1);
  assert.equal(createPauseControl({}).acquire('user'), false);
  assert.equal(createPauseControl({ pause: () => false, resume: () => {} }).acquire('user'), false);
});

// ── sender over the outbox (EG-LR-3) ────────────────────────────────────────

function memoryStore(): OutboxStore & { rows: Map<string, OutboxEntry> } {
  const rows = new Map<string, OutboxEntry>();
  return {
    rows,
    persistent: true,
    async list() { return [...rows.values()].map((row) => ({ ...row })); },
    async put(entry) { rows.set(entry.id, { ...entry }); },
    async remove(id) { rows.delete(id); },
    close() {},
  };
}

function senderFixture(results: SendResult[]) {
  const store = memoryStore();
  const sent: Array<{ id: string; bytes: Uint8Array }> = [];
  let now = 1_000_000;
  const timers: Array<() => void> = [];
  const sender = createSender({
    outbox: store,
    url: 'https://pf.example.test/api/projects/p/revision-tasks',
    send: async (entry) => { sent.push({ id: entry.id, bytes: entry.bytes }); return results.shift() ?? { outcome: 'done', status: 201 }; },
    now: () => now,
    timers: { setTimeout: (callback) => { timers.push(callback); return timers.length; }, clearTimeout: () => {} },
  });
  return { store, sent, sender, advance: (ms: number) => { now += ms; }, timers };
}

test('EG-LR-3: stored before sending; 2xx removes the entry', async () => {
  const { store, sent, sender } = senderFixture([{ outcome: 'done', status: 201, task: { id: 't1', title: 'x' } }]);
  const bytes = new TextEncoder().encode('{"a":1}');
  const result = await sender.submit('id-1', bytes);
  assert.equal(result.outcome, 'done');
  assert.equal(sent.length, 1);
  assert.equal(store.rows.size, 0);
});

test('EG-LR-3: 400-class failures and 401/403 are kept and never resent automatically', async () => {
  const { store, sent, sender } = senderFixture([{ outcome: 'failed', status: 409, reason: 'revision_task_event_conflict' }, { outcome: 'config', status: 401 }]);
  await sender.submit('id-1', new Uint8Array([1]));
  await sender.submit('id-2', new Uint8Array([2]));
  assert.equal(store.rows.get('id-1')?.state, 'failed');
  assert.equal(store.rows.get('id-1')?.reason, 'revision_task_event_conflict');
  assert.equal(store.rows.get('id-2')?.state, 'config');
  sender.start();
  await new Promise((resolve) => setTimeout(resolve, 10));
  assert.equal(sent.length, 2, 'nothing is resent on start');
  await sender.resendAll();
  assert.deepEqual(sent.map((item) => item.id), ['id-1', 'id-2', 'id-2'], 'manual resend retries config, not failed');
  await sender.discard('id-1');
  assert.equal(store.rows.has('id-1'), false);
});

test('EG-LR-3 / PF-LR-1: retry backs off and resends the same bytes', async () => {
  const { store, sent, sender, advance, timers } = senderFixture([{ outcome: 'retry', status: 503 }, { outcome: 'retry', status: 0, reason: 'timeout' }, { outcome: 'done', status: 200, replayed: true }]);
  const bytes = new TextEncoder().encode('{"clientSubmissionId":"x"}');
  await sender.submit('id-1', bytes);
  const entry = store.rows.get('id-1')!;
  assert.equal(entry.attempts, 1);
  assert.equal(entry.nextAt - 1_000_000, 5000);
  advance(5000);
  timers.shift()!();
  await new Promise((resolve) => setTimeout(resolve, 10));
  assert.equal(store.rows.get('id-1')!.nextAt - 1_005_000, 10000);
  advance(10000);
  timers.pop()!();
  await new Promise((resolve) => setTimeout(resolve, 10));
  assert.equal(store.rows.size, 0);
  assert.equal(sent.length, 3);
  assert.ok(sent.every((item) => item.bytes === sent[0]!.bytes || Buffer.compare(Buffer.from(item.bytes), Buffer.from(bytes)) === 0));
});

test('EG-LR-3: a full outbox refuses new submissions before storing them', async () => {
  const { store, sender } = senderFixture(Array.from({ length: 20 }, () => ({ outcome: 'failed', status: 400 } as SendResult)));
  for (let i = 0; i < 20; i += 1) await sender.submit(`id-${i}`, new Uint8Array([i]));
  const result = await sender.submit('id-20', new Uint8Array([1]));
  assert.deepEqual(result, { outcome: 'rejected', reason: 'count' });
  assert.equal(store.rows.size, 20);
});

// ── Ergo C bridge (§5.4) ────────────────────────────────────────────────────

test('createErgoWasmHost: a Module without the bridge offers no features; each feature needs its functions', () => {
  const none = bridgeFeatures({});
  assert.ok(Object.values(none).every((value) => value === false));
  const fn = () => 0;
  const partial = bridgeFeatures({ [ERGO_BRIDGE.acquirePause!]: fn, [ERGO_BRIDGE.releasePause!]: fn, [ERGO_BRIDGE.boundariesAt!]: fn });
  assert.equal(partial.pause, true);
  assert.equal(partial.boundaries, false, 'JSON features need _malloc / _free / HEAPU8');
  const withMemory = bridgeFeatures({ _malloc: fn, _free: fn, HEAPU8: new Uint8Array(1), [ERGO_BRIDGE.boundariesAt!]: fn, [ERGO_BRIDGE.setInputCapture!]: fn });
  assert.equal(withMemory.boundaries, true);
  assert.equal(withMemory.inputCapture, true);
  assert.equal(withMemory.layout, false);
  assert.ok(Object.values(ERGO_BRIDGE).every((name) => /^_ergo_lr_[a-z_]+$/.test(name)));
});

test('C-42 bridgeJsonStep: the JSON is read only when its NUL fits too; otherwise ask for length + 1 bytes', () => {
  assert.deepEqual(bridgeJsonStep(10, 11), { action: 'read', length: 10 });
  assert.deepEqual(bridgeJsonStep(10, 10), { action: 'grow', capacity: 11 });
  assert.deepEqual(bridgeJsonStep(-1, 4096), { action: 'none' }, 'no bridge installed');
  assert.deepEqual(bridgeJsonStep(0, 4096), { action: 'none' });
  assert.deepEqual(bridgeJsonStep(2 * 1024 * 1024, 4096), { action: 'none' }, 'larger than the limit');
});

test('C-43 captureStep: ergo_lr_capture_poll 0 waits, 1 is ready, -1 ends the capture', () => {
  assert.equal(captureStep(0, 0, 0), 'pending');
  assert.equal(captureStep(1, 4, 2), 'ready');
  assert.equal(captureStep(-1, 0, 0), 'failed');
  assert.equal(captureStep(1, 0, 2), 'failed', 'a ready answer without a size is not an image');
});

test('C-44 layoutResultFromBridge: {unit,x,y,w,h} becomes {unit, rect:[x,y,w,h]}', () => {
  assert.deepEqual(layoutResultFromBridge({ unit: 'design-px', x: 1.5, y: 2, w: 30, h: 40 }), { unit: 'design-px', rect: [1.5, 2, 30, 40] });
  assert.equal(layoutResultFromBridge({ unit: 'px', rect: [1, 2, 3, 4] }), null);
  assert.equal(layoutResultFromBridge(null), null);
});

test('createErgoWasmHost: talks to the ergo_lr_* bridge (pause, boundaries with a grown buffer, layout by id)', () => {
  const fake = fakeErgoModule();
  const canvas = { getBoundingClientRect: () => ({ left: 100, top: 50 }) };
  const host = createErgoWasmHost(fake.Module, { canvas, requestFrame: (callback) => callback() });
  assert.ok(Object.values(host.features).every(Boolean));

  assert.equal(host.pause?.(), true);
  assert.equal(fake.calls.pauseReason, 'live_review');
  assert.equal(host.isPaused?.(), true);
  host.resume?.();
  assert.deepEqual(fake.calls.released, [7]);

  fake.boundaries = [{ kind: 'ui', id: 'hp', path: 'hud/hp', label: 'HP '.repeat(2000), rect: [10, 20, 30, 40], attrs: {}, editable: true }];
  const hits = host.boundariesAt?.(110, 70) ?? [];
  assert.deepEqual(fake.calls.boundaryPoint, [10, 20], 'client point → CSS px from the canvas origin');
  assert.equal(fake.calls.boundaryCapacities.length, 2, 'the 4 KiB buffer was short; retried with length + 1');
  assert.equal(fake.calls.boundaryCapacities[1], fake.lastJsonLength + 1);
  assert.equal(hits.length, 1);
  assert.deepEqual(hits[0]!.rect, { x: 110, y: 70, width: 30, height: 40 });
  assert.deepEqual(hits[0]!.target, { kind: 'ui', id: 'hp', path: 'hud/hp', label: 'HP '.repeat(2000), attrs: {} });

  const layout = host.layout!;
  assert.equal(layout.editable(hits[0]!), true);
  assert.equal(fake.calls.editableId, 'hp', 'layoutEditable takes the target id');
  assert.deepEqual(layout.apply(hits[0]!, { x: 120, y: 60, width: 30, height: 40 }), { unit: 'design-px', rect: [20, 10, 30, 40] });
  assert.deepEqual(fake.calls.applied, ['hp', 20, 10, 30, 40]);
  fake.refuseLayout = true;
  assert.equal(layout.apply(hits[0]!, { x: 0, y: 0, width: 1, height: 1 }), null, '-1 = refused');
  layout.revert(hits[0]!);
  assert.equal(fake.calls.reverted, 'hp');

  host.setInputCapture?.('all');
  assert.equal(fake.calls.inputCapture, 2);
});

test('createErgoWasmHost: capture waits on 0, copies on 1 and gives up on -1', async () => {
  const fake = fakeErgoModule();
  const canvas = { getBoundingClientRect: () => ({ left: 0, top: 0 }) };
  const host = createErgoWasmHost(fake.Module, { canvas, requestFrame: (callback) => setImmediate(callback) });
  fake.capturePolls = [0, 0, -1];
  assert.equal(await host.capture?.(), null);
  assert.equal(fake.capturePolls.length, 0, 'polled until -1');

  const drawn: Array<{ width: number; height: number; data: Uint8ClampedArray }> = [];
  const globals = globalThis as Record<string, unknown>;
  globals.document = { createElement: () => ({ width: 0, height: 0, getContext: () => ({ putImageData: (image: { width: number; height: number; data: Uint8ClampedArray }) => drawn.push(image) }) }) };
  globals.ImageData = class { constructor(public data: Uint8ClampedArray, public width: number, public height: number) {} };
  try {
    fake.capturePolls = [0, 1];
    fake.image = { width: 2, height: 1, rgba: [1, 2, 3, 4, 5, 6, 7, 8] };
    const target = await host.capture?.();
    assert.ok(target);
    assert.deepEqual(drawn.map((image) => [image.width, image.height, [...image.data]]), [[2, 1, [1, 2, 3, 4, 5, 6, 7, 8]]]);
  } finally {
    delete globals.document;
    delete globals.ImageData;
  }
});

// ── tools and settings ──────────────────────────────────────────────────────

test('layout tool: resizing keeps a 4 px minimum; toolbar snaps to corners and edge centres', () => {
  const rect = { x: 10, y: 10, width: 100, height: 50 };
  assert.deepEqual(dragRect(rect, 'move', 5, -5), { x: 15, y: 5, width: 100, height: 50 });
  assert.deepEqual(dragRect(rect, 'se', 10, 10), { x: 10, y: 10, width: 110, height: 60 });
  assert.deepEqual(dragRect(rect, 'nw', 200, 200), { x: 106, y: 56, width: 4, height: 4 });
  assert.equal(snapAnchor(10, 10, 900, 600), 'top-left');
  assert.equal(snapAnchor(890, 300, 900, 600), 'right');
  assert.equal(snapAnchor(450, 590, 900, 600), 'bottom');
});
