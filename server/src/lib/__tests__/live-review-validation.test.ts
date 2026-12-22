import { test } from 'node:test';
import assert from 'node:assert/strict';
import { liveReviewSubmissionSchema, LIVE_REVIEW_LIMITS, type LiveReviewSubmission } from '../../../../shared/live-review.ts';
import { decodeSubmissionImages } from '../revision-task-images.ts';
import { AppError } from '../errors.ts';
import { imageBase64, JPEG_HEAD, PNG_HEAD, WEBP_HEAD, submission } from './live-review-fixture.ts';

const ok = (value: unknown) => liveReviewSubmissionSchema.safeParse(value).success;
const MIB = 1024 * 1024;
const shot = (id: string, dataBase64?: string) => ({
  id, viewport: { width: 100, height: 100, scale: 1 }, ...(dataBase64 ? { image: { contentType: 'image/jpeg' as const, dataBase64 } } : {}),
});
const pen = (id: string, strokes: number[][]) => ({ id, shotId: 's1', kind: 'pen' as const, note: '', strokes });

test('PF-LR §7: the reference submission is valid', () => {
  assert.equal(ok(submission()), true);
});

test('PF-LR §7: counts of shots and annotations', () => {
  const shots = Array.from({ length: 9 }, (_, i) => shot(`s${i + 1}`));
  assert.equal(ok(submission({ shots: shots.slice(0, 8) })), true);
  assert.equal(ok(submission({ shots })), false);
  assert.equal(ok(submission({ shots: [] })), false);
  const many = Array.from({ length: 65 }, (_, i) => pen(`a${i}`, [[0, 0, 1, 1]]));
  assert.equal(ok(submission({ annotations: many.slice(0, 64) })), true);
  assert.equal(ok(submission({ annotations: many })), false);
  assert.equal(ok(submission({ annotations: [] })), false);
});

test('PF-LR §7: ids are unique and every shotId exists', () => {
  assert.equal(ok(submission({ shots: [shot('s1'), shot('s1')] })), false);
  assert.equal(ok(submission({ annotations: [pen('a1', [[0, 0, 1, 1]]), pen('a1', [[0, 0, 1, 1]])] })), false);
  assert.equal(ok(submission({ annotations: [{ ...pen('a1', [[0, 0, 1, 1]]), shotId: 'missing' }] })), false);
});

test('PF-LR §7: rect must stay inside 0..10000 with a positive size', () => {
  const select = (rect: [number, number, number, number]) => submission({ annotations: [{ id: 'a1', shotId: 's1', kind: 'select', note: '', rect }] });
  assert.equal(ok(select([0, 0, 10000, 10000])), true);
  assert.equal(ok(select([0, 0, 0, 10])), false);
  assert.equal(ok(select([0, 0, 10, 0])), false);
  assert.equal(ok(select([5000, 0, 5001, 10])), false);
  assert.equal(ok(select([0, 9999, 10, 2])), false);
  assert.equal(ok(select([-1, 0, 10, 10])), false);
  assert.equal(ok(select([0.5, 0, 10, 10])), false);
  // select requires rect
  assert.equal(ok(submission({ annotations: [{ id: 'a1', shotId: 's1', kind: 'select', note: '' } as never] })), false);
});

test('PF-LR §7: strokes have an even length of 4..1024 and stay within the totals', () => {
  assert.equal(ok(submission({ annotations: [pen('a1', [[0, 0, 1]])] })), false);
  assert.equal(ok(submission({ annotations: [pen('a1', [[0, 0]])] })), false);
  assert.equal(ok(submission({ annotations: [pen('a1', [Array(1024).fill(1)])] })), true);
  assert.equal(ok(submission({ annotations: [pen('a1', [Array(1026).fill(1)])] })), false);
  assert.equal(ok(submission({ annotations: [pen('a1', [[0, 0, 10001, 1]])] })), false);
  assert.equal(ok(submission({ annotations: [pen('a1', [])] })), false);
  assert.equal(ok(submission({ annotations: [pen('a1', Array(33).fill([0, 0, 1, 1]))] })), false);
  // 9 annotations × 32 strokes = 288 strokes > 256
  const strokesOver = Array.from({ length: 9 }, (_, i) => pen(`a${i}`, Array(32).fill([0, 0, 1, 1])));
  assert.equal(ok(submission({ annotations: strokesOver })), false);
  assert.equal(ok(submission({ annotations: strokesOver.slice(0, 8) })), true);
  // 33 strokes × 512 points = 16896 points > 16384
  const pointsOver = Array.from({ length: 33 }, (_, i) => pen(`a${i}`, [Array(1024).fill(1)]));
  assert.equal(ok(submission({ annotations: pointsOver })), false);
  assert.equal(ok(submission({ annotations: pointsOver.slice(0, 32) })), true);
});

test('PF-LR §7: note length and control characters', () => {
  const withNote = (note: string) => submission({ annotations: [{ ...pen('a1', [[0, 0, 1, 1]]), note }] });
  assert.equal(ok(withNote('a'.repeat(LIVE_REVIEW_LIMITS.noteChars))), true);
  assert.equal(ok(withNote('a'.repeat(LIVE_REVIEW_LIMITS.noteChars + 1))), false);
  assert.equal(ok(withNote('一行目\n二行目')), true);
  assert.equal(ok(withNote('tab\there')), false);
  assert.equal(ok(withNote('cr\rhere')), false);
  assert.equal(ok(withNote('bell\u0007')), false);
});

test('PF-LR §7: target kind, text length and attrs size', () => {
  const withTarget = (target: unknown) => submission({ annotations: [{ id: 'a1', shotId: 's1', kind: 'select', note: '', rect: [0, 0, 1, 1], target } as never] });
  assert.equal(ok(withTarget({ kind: 'dom', label: 'x'.repeat(512) })), true);
  assert.equal(ok(withTarget({ kind: 'dom', label: 'x'.repeat(513) })), false);
  assert.equal(ok(withTarget({ kind: 'widget' })), false);
  assert.equal(ok(withTarget({ kind: 'dom', attrs: { text: 'x'.repeat(2030) } })), true);
  assert.equal(ok(withTarget({ kind: 'dom', attrs: { text: 'x'.repeat(2040) } })), false);
});

test('PF-LR §7: app fields and the contract header', () => {
  assert.equal(ok({ ...submission(), schema: 'pf-live-review/2' }), false);
  assert.equal(ok({ ...submission(), clientSubmissionId: '0b6f8a52-1c2d-1e3f-8a9b-0c1d2e3f4a5b' }), false);
  assert.equal(ok({ ...submission(), app: { ...submission().app, engine: 'godot' } }), false);
  assert.equal(ok({ ...submission(), app: { ...submission().app, platform: 'Windows' } }), false);
  assert.equal(ok({ ...submission(), app: { ...submission().app, platform: 'x'.repeat(33) } }), false);
  assert.equal(ok({ ...submission(), extra: true }), false);
});

test('PF-LR §7: image type, signature and sizes', () => {
  const decode = (value: LiveReviewSubmission) => decodeSubmissionImages(liveReviewSubmissionSchema.parse(value).shots);
  const withImage = (contentType: 'image/jpeg' | 'image/png' | 'image/webp', dataBase64: string) =>
    submission({ shots: [{ ...shot('s1'), image: { contentType, dataBase64 } }] });
  assert.equal(decode(withImage('image/png', imageBase64(PNG_HEAD))).length, 1);
  assert.equal(decode(withImage('image/webp', imageBase64(WEBP_HEAD))).length, 1);
  assert.equal(ok({ ...withImage('image/jpeg', imageBase64(JPEG_HEAD)), shots: [{ ...shot('s1'), image: { contentType: 'image/gif', dataBase64: imageBase64(JPEG_HEAD) } }] }), false);
  // the leading bytes must match the declared type
  assert.throws(() => decode(withImage('image/png', imageBase64(JPEG_HEAD))),
    (error: unknown) => error instanceof AppError && error.status === 400 && JSON.stringify(error.detail).includes('image_signature_mismatch'));
  // 1 MiB per image
  const [exact] = decode(withImage('image/jpeg', imageBase64(JPEG_HEAD, MIB)));
  assert.equal(exact!.byteLength, MIB);
  assert.equal(ok(withImage('image/jpeg', imageBase64(JPEG_HEAD, MIB + 1))), false);
  // 4 MiB per submission
  const four = Array.from({ length: 4 }, (_, i) => shot(`s${i + 1}`, imageBase64(JPEG_HEAD, MIB)));
  assert.equal(decode(submission({ shots: four })).length, 4);
  const five = [...four, shot('s5', imageBase64(JPEG_HEAD, 16))];
  assert.equal(ok(submission({ shots: five })), false);
  assert.equal(ok(withImage('image/jpeg', '!!!!')), false);
});
