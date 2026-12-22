import { test } from 'node:test';
import assert from 'node:assert/strict';
import { LIVE_REVIEW_LIMITS, liveReviewSubmissionSchema } from '../../../../shared/live-review.ts';
import {
  LIMITS, CLIENT_LIMITS, addPen, addSelect, addShot, createDraft, eraseAt, findShotFor, normalizeApp, removeAnnotation,
  serializeSubmission, strokeToNormalized, upsertLayout, uuidV4, pickResult, submissionEndpoint,
} from '../../../../libraries/browser-live-review/core.mjs';
import type { DraftShot, LiveReviewAnnotation, Viewport } from '../../../../libraries/browser-live-review/core.mjs';
import {
  buildSubmission, checkOutboxAdmission, classifySendStatus, describeDomTarget, fitImagesToBudget, normalizeRect, retryDelayMs,
  simplifyStroke, upsertLayoutAnnotation, validateEndpoint,
} from '../browser-live-review.ts';
import { el, page } from './browser-live-review-fixture.ts';

const VIEWPORT: Viewport = { x: 0, y: 0, width: 1000, height: 500, scale: 1 };
const shot = (id: string): DraftShot => ({ id, viewport: { width: 1000, height: 500, scale: 1 }, paused: true, layout: false });

test('live-review §7: the library limits equal the server validation limits', () => {
  for (const [key, value] of Object.entries(LIMITS)) {
    assert.equal(value, (LIVE_REVIEW_LIMITS as Record<string, number>)[key], `LIMITS.${key}`);
  }
  assert.equal(CLIENT_LIMITS.strokePointsMax * 2, LIVE_REVIEW_LIMITS.strokeLengthMax);
});

test('C-30 simplifyStroke: keeps the ends, drops points within the tolerance, keeps corners', () => {
  const straight = [0, 0, 10, 0.5, 20, -0.5, 30, 0];
  assert.deepEqual(simplifyStroke(straight, 1.5), [0, 0, 30, 0]);
  const corner = [0, 0, 50, 0, 50, 50];
  assert.deepEqual(simplifyStroke(corner, 1.5), corner);
  assert.deepEqual(simplifyStroke([5, 5], 1.5), [5, 5]);
  const long = Array.from({ length: 4000 }, (_, i) => [i, Math.sin(i / 7) * 40]).flat();
  const result = simplifyStroke(long, 1.5);
  assert.deepEqual(result.slice(0, 2), [0, 0]);
  assert.deepEqual(result.slice(-2), long.slice(-2));
});

test('live-review §7: strokes become normalized integers, ≤ 512 points, at least 2 points', () => {
  const zigzag = Array.from({ length: 3000 }, (_, i) => [i % 1000, (i % 2) * 400]).flat();
  const stroke = strokeToNormalized(zigzag, VIEWPORT)!;
  assert.ok(stroke.length / 2 <= 512 && stroke.length % 2 === 0);
  assert.ok(stroke.every((value) => Number.isInteger(value) && value >= 0 && value <= 10000));
  assert.deepEqual(strokeToNormalized([100, 100], VIEWPORT), [1000, 2000, 1000, 2000]);
  assert.equal(strokeToNormalized([], VIEWPORT), null);
});

test('C-31 normalizeRect: clipped to the viewport, integers, positive size; outside → null', () => {
  assert.deepEqual(normalizeRect({ x: 100, y: 50, width: 200, height: 100 }, VIEWPORT), [1000, 1000, 2000, 2000]);
  assert.deepEqual(normalizeRect({ x: -50, y: -50, width: 100, height: 100 }, VIEWPORT), [0, 0, 500, 1000]);
  assert.deepEqual(normalizeRect({ x: 900, y: 400, width: 500, height: 500 }, VIEWPORT), [9000, 8000, 1000, 2000]);
  assert.equal(normalizeRect({ x: 2000, y: 0, width: 10, height: 10 }, VIEWPORT), null);
  const tiny = normalizeRect({ x: 999.99, y: 0, width: 0.001, height: 1 }, VIEWPORT)!;
  assert.ok(tiny[2] >= 1 && tiny[0] + tiny[2] <= 10000);
  const offset = normalizeRect({ x: 60, y: 30, width: 100, height: 50 }, { x: 10, y: 20, width: 1000, height: 500 });
  assert.deepEqual(offset, [500, 200, 1000, 1000]);
});

test('C-32 describeDomTarget: stable selector, pfId / testId, no text from inputs', () => {
  const button = el('button', { class: 'btn primary', 'data-pf-id': 'el_01', role: 'button' }, 'セーブ');
  const second = el('div', {}, el('span', {}, 'a'), el('span', {}, 'b'));
  page(el('main', {}, button, second));
  const target = describeDomTarget(button);
  assert.equal(target.kind, 'dom');
  assert.equal(target.id, 'el_01');
  assert.equal(target.attrs.pfId, 'el_01');
  assert.equal(target.attrs.text, 'セーブ');
  assert.deepEqual(target.attrs.classes, ['btn', 'primary']);
  assert.equal(target.path, '[data-pf-id="el_01"]');
  const span = second.children[1]!;
  assert.equal(describeDomTarget(span).path, 'html > body > main > div > span:nth-of-type(2)');

  const form = el('form', { id: 'login' }, el('label', {}, '名前'), el('textarea', {}, '秘密の下書き'), el('input', { type: 'password', value: 'pw' }));
  page(form);
  const formTarget = describeDomTarget(form);
  assert.equal(formTarget.attrs.text, '名前');
  assert.equal(formTarget.path, '#login');
  assert.ok(!JSON.stringify(formTarget).includes('秘密'));
  assert.ok(!JSON.stringify(formTarget).includes('pw'));
  const editable = el('div', { contenteditable: 'true' }, '下書き');
  page(editable);
  assert.equal(describeDomTarget(editable).attrs.text, undefined);
  assert.equal(describeDomTarget(editable).label, 'div');
});

test('C-32 describeDomTarget: text ≤ 80 chars, classes ≤ 8, attrs ≤ 2 KiB, generated ids are not anchors', () => {
  const classes = Array.from({ length: 12 }, (_, i) => `c${i}`).join(' ');
  const long = el('p', { class: classes, id: 'item-12345678' }, 'あ'.repeat(200));
  page(long);
  const target = describeDomTarget(long);
  assert.equal([...(target.attrs.text as string)].length, 80);
  assert.equal((target.attrs.classes as string[]).length, 8);
  assert.ok(!target.path.startsWith('#'));
  const huge = el('div', { class: 'x'.repeat(3000), 'data-testid': 't'.repeat(600) }, 'y');
  page(huge);
  const big = describeDomTarget(huge);
  assert.ok(new TextEncoder().encode(JSON.stringify(big.attrs)).length <= 2048);
  assert.ok([...big.id].length <= 512);
});

function sampleDraft() {
  let draft = createDraft();
  const added = addShot(draft, { viewport: { width: 1000, height: 500, scale: 1 }, paused: true, pauseEpoch: 1, layoutVersion: 0, layout: false })!;
  draft = added.draft;
  draft = addSelect(draft, { shotId: added.shotId, rect: [100, 100, 2000, 2000], target: { kind: 'dom', id: 'hp', path: '#hp', label: 'HP' }, note: 'もう少し左' })!.draft;
  draft = addPen(draft, { shotId: added.shotId, strokes: [[0, 0, 100, 100, 200, 50]], note: '' })!.draft;
  return draft;
}

test('C-33 buildSubmission: the body passes the server validation (shared/live-review.ts)', () => {
  const draft = sampleDraft();
  const unused = addShot(draft, { viewport: { width: 1, height: 1, scale: 1 }, layout: false })!.draft;
  const body = buildSubmission({
    clientSubmissionId: uuidV4(), createdAt: new Date().toISOString(), app: { name: 'Demo', build: '1.0', platform: 'Web' },
    shots: unused.shots, annotations: unused.annotations,
  });
  assert.equal(body.shots.length, 1, 'shots without annotations are not sent');
  const parsed = liveReviewSubmissionSchema.safeParse(body);
  assert.ok(parsed.success, JSON.stringify(parsed.success ? null : parsed.error.issues));
  const bytes = serializeSubmission(body);
  assert.deepEqual(JSON.parse(new TextDecoder().decode(bytes)), body);
  assert.equal(normalizeApp({ name: ' A ', platform: 'Windows 11' }).platform, 'windows11');
  assert.equal(normalizeApp({ name: 'A', engine: 'other' }).engine, 'other');
  assert.throws(() => normalizeApp({ name: ' ' }));
});

test('C-33 buildSubmission: a layout annotation with host rects passes the server validation', () => {
  let draft = createDraft();
  const added = addShot(draft, { viewport: { width: 1000, height: 500, scale: 1 }, paused: true, pauseEpoch: 1, layout: true })!;
  draft = upsertLayout(added.draft, {
    shotId: added.shotId, target: { kind: 'dom', id: 'el_01', attrs: { pfId: 'el_01' } }, rect: [100, 100, 2000, 1000], toRect: [50, 60, 2000, 1000],
    host: { unit: 'css-px', from: [10, 5, 200, 50], to: [5, 3, 200, 50] },
  })!.draft;
  const body = buildSubmission({ clientSubmissionId: uuidV4(), createdAt: new Date().toISOString(), app: { name: 'Demo' }, shots: draft.shots, annotations: draft.annotations });
  const parsed = liveReviewSubmissionSchema.safeParse(body);
  assert.ok(parsed.success, JSON.stringify(parsed.success ? null : parsed.error.issues));
});

test('C-33 buildSubmission: refuses an empty draft and unknown shots', () => {
  assert.throws(() => buildSubmission({ clientSubmissionId: uuidV4(), createdAt: '2026-12-22T00:00:00.000Z', app: { name: 'A' }, shots: [shot('s1')], annotations: [] }));
  const orphan: LiveReviewAnnotation = { id: 'a1', shotId: 'missing', kind: 'select', note: '', rect: [0, 0, 1, 1] };
  assert.throws(() => buildSubmission({ clientSubmissionId: uuidV4(), createdAt: '2026-12-22T00:00:00.000Z', app: { name: 'A' }, shots: [shot('s1')], annotations: [orphan] }));
});

test('C-34 classifySendStatus: the EG-LR-3 table', () => {
  for (const status of [200, 201]) assert.equal(classifySendStatus(status), 'done');
  for (const status of [400, 404, 409, 413, 422, 302]) assert.equal(classifySendStatus(status), 'failed');
  for (const status of [401, 403]) assert.equal(classifySendStatus(status), 'config');
  for (const status of [429, 500, 502, 503, 0]) assert.equal(classifySendStatus(status), 'retry');
});

test('C-35 retryDelayMs: 5 s doubling, capped at 1 hour', () => {
  assert.deepEqual([0, 1, 2, 3].map(retryDelayMs), [5000, 10000, 20000, 40000]);
  assert.equal(retryDelayMs(9), 2_560_000); // 5 s × 2^9, still under the cap
  assert.equal(retryDelayMs(10), 3_600_000); // 5 s × 2^10 would be 5 120 s, so the 1 hour cap applies
  assert.equal(retryDelayMs(100), 3_600_000);
});

test('C-36 checkOutboxAdmission: 20 entries or 64 MiB including the new body', () => {
  const entry = (size: number) => ({ bytes: new Uint8Array(size) });
  assert.equal(checkOutboxAdmission(Array.from({ length: 19 }, () => entry(1)), 1).ok, true);
  assert.deepEqual(checkOutboxAdmission(Array.from({ length: 20 }, () => entry(1)), 1), { ok: false, reason: 'count' });
  const MIB = 1024 * 1024;
  assert.equal(checkOutboxAdmission([entry(60 * MIB)], 4 * MIB).ok, true);
  assert.deepEqual(checkOutboxAdmission([entry(60 * MIB)], 4 * MIB + 1), { ok: false, reason: 'bytes' });
});

test('C-37 upsertLayoutAnnotation: one per part, first rect kept, removed when moved back (EG-LR-12)', () => {
  const target = { kind: 'ui' as const, id: 'hud/hp' };
  const first = upsertLayoutAnnotation([], { shotId: 's1', target, rect: [0, 0, 100, 100], toRect: [10, 0, 100, 100] }, 'a1');
  assert.equal(first.action, 'added');
  const second = upsertLayoutAnnotation(first.annotations, { shotId: 's1', target, rect: [10, 0, 100, 100], toRect: [20, 5, 100, 100] }, 'a2');
  assert.equal(second.action, 'updated');
  assert.equal(second.annotations.length, 1);
  const moved = second.annotations[0]!;
  assert.ok(moved.kind === 'layout');
  assert.deepEqual(moved.rect, [0, 0, 100, 100]);
  assert.deepEqual(moved.toRect, [20, 5, 100, 100]);
  const back = upsertLayoutAnnotation(second.annotations, { shotId: 's1', target, rect: [20, 5, 100, 100], toRect: [0, 0, 100, 100] }, 'a3');
  assert.equal(back.action, 'removed');
  assert.equal(back.annotations.length, 0);
  assert.equal(upsertLayoutAnnotation([], { shotId: 's1', target, rect: [0, 0, 1, 1], toRect: [0, 0, 1, 1] }, 'a1').action, 'unchanged');
  const hosted = upsertLayoutAnnotation([], { shotId: 's1', target, rect: [0, 0, 100, 100], toRect: [10, 0, 100, 100], host: { unit: 'px', from: [0, 0, 10, 10], to: [1, 0, 10, 10] } }, 'a1');
  const again = upsertLayoutAnnotation(hosted.annotations, { shotId: 's1', target, rect: [10, 0, 100, 100], toRect: [30, 0, 100, 100], host: { unit: 'px', from: [1, 0, 10, 10], to: [3, 0, 10, 10] } }, 'a2');
  const kept = again.annotations[0]!;
  assert.ok(kept.kind === 'layout' && kept.host);
  assert.deepEqual(kept.host.from, [0, 0, 10, 10]);
  assert.deepEqual(kept.host.to, [3, 0, 10, 10]);
});

test('live-review §6.3: shots are shared while paused, one per mark while running, 8 at most', () => {
  let draft = createDraft();
  const context = { paused: true, pauseEpoch: 3, layout: false, layoutVersion: 0 };
  assert.equal(findShotFor(draft, context), null);
  const added = addShot(draft, { viewport: { width: 1, height: 1, scale: 1 }, paused: true, pauseEpoch: 3, layoutVersion: 0, layout: false })!;
  draft = added.draft;
  assert.equal(findShotFor(draft, context), added.shotId);
  assert.equal(findShotFor(draft, { ...context, pauseEpoch: 4 }), null, 'a new pause gets a new shot');
  assert.equal(findShotFor(draft, { ...context, layoutVersion: 1 }), null, 'marks after a layout change use the current screen');
  assert.equal(findShotFor(draft, { ...context, layout: true }), null, 'layout annotations use their own shot');
  assert.equal(findShotFor(draft, { ...context, paused: false }), null, 'running: one shot per mark');
  for (let i = 0; i < 7; i += 1) draft = addShot(draft, { viewport: { width: 1, height: 1, scale: 1 }, layout: false })!.draft;
  assert.equal(addShot(draft, { viewport: { width: 1, height: 1, scale: 1 }, layout: false }), null);
});

test('live-review §6.2: the eraser removes touched strokes, selections and reverts layouts', () => {
  let draft = sampleDraft();
  draft = upsertLayout(draft, { shotId: draft.shots[0]!.id, target: { kind: 'ui', id: 'p' }, rect: [5000, 5000, 1000, 1000], toRect: [6000, 6000, 1000, 1000] })!.draft;
  const nothing = eraseAt(draft, 900, 400, VIEWPORT, 4);
  assert.equal(nothing.changed, false);
  const pen = eraseAt(draft, 4, 2, VIEWPORT, 4);
  assert.equal(pen.draft.annotations.some((item) => item.kind === 'select'), true, 'the selection frame was not touched');
  assert.equal(pen.changed, true);
  assert.equal(pen.draft.annotations.some((item) => item.kind === 'pen'), false, 'a pen annotation without strokes disappears');
  const select = eraseAt(pen.draft, 10, 25, VIEWPORT, 4);
  assert.equal(select.draft.annotations.some((item) => item.kind === 'select'), false);
  const layout = eraseAt(select.draft, 600, 300, VIEWPORT, 4);
  assert.equal(layout.reverted.length, 1);
  assert.equal(layout.draft.annotations.length, 0);
  assert.equal(layout.draft.shots.length, 0, 'unused shots are pruned');
  const removed = removeAnnotation(sampleDraft(), 'a1');
  assert.equal(removed.removed?.id, 'a1');
});

test('C-40 validateEndpoint: https, loopback http, no credentials / query / fragment', () => {
  assert.equal(validateEndpoint('https://pf.example.test/x'), 'https://pf.example.test/x');
  assert.ok(validateEndpoint('http://127.0.0.1:9/x'));
  assert.ok(validateEndpoint('http://localhost/x'));
  assert.ok(validateEndpoint('http://[::1]/x'));
  for (const bad of ['http://pf.example.test/x', 'https://u:p@pf.example.test/', 'https://pf.example.test/?a=1', 'https://pf.example.test/#f', 'ftp://127.0.0.1/', 'not a url']) {
    assert.throws(() => validateEndpoint(bad), bad);
  }
  assert.equal(validateEndpoint('/api/review/revision-tasks', 'https://game.example.test/play'), 'https://game.example.test/api/review/revision-tasks');
  assert.equal(submissionEndpoint({ baseUrl: 'https://pf.example.test/', projectId: 'p 1' }), 'https://pf.example.test/api/projects/p%201/revision-tasks');
  assert.throws(() => submissionEndpoint({ baseUrl: 'https://pf.example.test' }));
});

test('C-41 fitImagesToBudget: total within the budget, dropping from the last shot', () => {
  assert.deepEqual(fitImagesToBudget([3, 3, 3], 10), [true, true, true]);
  assert.deepEqual(fitImagesToBudget([3, 3, 3, 3], 10), [true, true, true, false]);
  assert.deepEqual(fitImagesToBudget([3, null, 5, 4], 8), [true, false, true, false]);
  assert.deepEqual(fitImagesToBudget([], 8), []);
});

test('live-review §7: only task / replayed / warnings are read from a response', () => {
  const picked = pickResult(JSON.stringify({ task: { id: 't1', title: 'x', payload: 'secret' }, replayed: true, warnings: ['unknown_layout'], extra: 1 }));
  assert.deepEqual(picked, { task: { id: 't1', title: 'x' }, replayed: true, warnings: ['unknown_layout'] });
  assert.deepEqual(pickResult('not json'), {});
});
