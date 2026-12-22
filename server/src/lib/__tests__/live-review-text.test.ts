import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  LIVE_REVIEW_LIMITS, annotationLine, revisionTaskFragmentContent, revisionTaskTitle, type LiveReviewAnnotation,
} from '../../../../shared/live-review.ts';
import { buildRevisionTaskRecord, rawBodySha256 } from '../revision-task-record.ts';
import { submission } from './live-review-fixture.ts';

test('PF-LR §8.2: the title uses the first scene name, falling back to the app name', () => {
  assert.equal(revisionTaskTitle(submission()), '「ホーム」への指摘 2 件');
  const noScene = submission();
  noScene.shots[0] = { ...noScene.shots[0]!, scene: undefined };
  assert.equal(revisionTaskTitle(noScene), '「AdventureCube」への指摘 2 件');
});

test('PF-LR §8.3: the fragment body lists every annotation and ends with the task id', () => {
  assert.equal(revisionTaskFragmentContent(submission(), '01JTASK'), [
    '[ライブレビュー] ホーム (AdventureCube 1.4.0+abc123)',
    '1. [選択: HP Bar (hud/hp_bar)] HP バーをもう少し左へ',
    '2. [赤ペン] ここの余白を詰める',
    '仕様修正タスク: 01JTASK',
  ].join('\n'));
});

test('PF-LR §8.3: each annotation is clipped to 300 chars with an ellipsis', () => {
  const long: LiveReviewAnnotation = { id: 'a', shotId: 's1', kind: 'pen', note: 'あ'.repeat(400), strokes: [[0, 0, 1, 1]] };
  const line = annotationLine(long, 0);
  assert.ok(line.endsWith('…'));
  assert.equal([...line.slice('1. '.length)].length, LIVE_REVIEW_LIMITS.fragmentNoteChars + 1);
  const exact: LiveReviewAnnotation = { ...long, note: 'あ'.repeat(300 - '[赤ペン] '.length) };
  assert.ok(!annotationLine(exact, 0).endsWith('…'));
  // line breaks in a note do not break the one-line-per-annotation layout
  assert.equal(annotationLine({ ...long, note: '上\n下' }, 1), '2. [赤ペン] 上 下');
});

test('PF-LR §8.3: a body exactly at the limit is kept, one char over drops trailing annotations', () => {
  const value = submission();
  const full = revisionTaskFragmentContent(value, 'T');
  assert.equal(revisionTaskFragmentContent(value, 'T', full.length), full);
  const cut = revisionTaskFragmentContent(value, 'T', full.length - 1);
  assert.ok(cut.length <= full.length - 1);
  assert.ok(cut.includes('ほか 1 件'));
  assert.ok(!cut.includes('2. [赤ペン]'));
  assert.ok(cut.endsWith('\n仕様修正タスク: T'));
});

test('PF-LR §8.3: the largest submission stays within 20000 chars', () => {
  const value = submission({
    app: { name: 'N'.repeat(128), build: 'B'.repeat(128), platform: 'windows', engine: 'ergo' },
    annotations: Array.from({ length: 64 }, (_, i): LiveReviewAnnotation => ({
      id: `a${i}`, shotId: 's1', kind: 'pen', note: 'x'.repeat(2000), strokes: [[0, 0, 1, 1]] })),
  });
  value.shots[0] = { ...value.shots[0]!, scene: { name: 'S'.repeat(200) } };
  const body = revisionTaskFragmentContent(value, '01JTASKID');
  assert.ok(body.length <= LIVE_REVIEW_LIMITS.fragmentChars, `length ${body.length}`);
  assert.match(body, /ほか \d+ 件/);
  assert.ok(body.endsWith('\n仕様修正タスク: 01JTASKID'));
});

test('PF-LR §8.1: the stored payload drops image bytes but keeps the image type', () => {
  const record = buildRevisionTaskRecord(submission(), '01JTASK');
  assert.ok(!record.payloadJson.includes('dataBase64'));
  const payload = JSON.parse(record.payloadJson) as { shots: Array<{ image?: { contentType: string } }> };
  assert.deepEqual(payload.shots[0]!.image, { contentType: 'image/jpeg' });
  assert.equal(record.annotationCount, 2);
  assert.equal(record.firstLayoutId, null);
});

test('PF-LR-1: the digest is taken from the raw bytes without normalizing', () => {
  const a = new TextEncoder().encode('{"a":1}');
  const b = new TextEncoder().encode('{ "a": 1 }');
  assert.notEqual(rawBodySha256(a), rawBodySha256(b));
  assert.equal(rawBodySha256(a), rawBodySha256(new TextEncoder().encode('{"a":1}')));
});
