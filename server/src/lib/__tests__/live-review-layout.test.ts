import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  annotationKindLabel, annotationLine, layoutDelta, liveReviewSubmissionSchema, revisionTaskFragmentContent,
  type LiveReviewAnnotation, type LiveReviewLayoutAnnotation,
} from '../../../../shared/live-review.ts';
import { submission } from './live-review-fixture.ts';

const layout = (over: Partial<LiveReviewLayoutAnnotation> = {}): LiveReviewLayoutAnnotation => ({
  id: 'a3', shotId: 's1', kind: 'layout', note: 'HP バーを左上へ寄せる',
  target: { kind: 'ui', id: 'hud/hp_bar', path: 'hud/hp_bar', label: 'HP Bar', attrs: { pfId: 'el_1' } },
  rect: [120, 80, 2400, 300], toRect: [60, 60, 2400, 300],
  ...over,
});

const issues = (annotations: unknown[]): string[] => {
  const parsed = liveReviewSubmissionSchema.safeParse({ ...submission(), annotations });
  return parsed.success ? [] : parsed.error.issues.map((issue) => issue.message);
};

test('§17.3: a layout annotation with target, rect and toRect is accepted (with or without host)', () => {
  assert.deepEqual(issues([layout()]), []);
  assert.deepEqual(issues([layout({ host: { unit: 'px', from: [23, 9, 461, 32], to: [12.5, 6, 461, 32] } })]), []);
});

test('§17.3: layout needs a target (null not allowed), a toRect and a real move', () => {
  const { target: _target, ...withoutTarget } = layout();
  assert.notDeepEqual(issues([withoutTarget]), []);
  assert.notDeepEqual(issues([{ ...layout(), target: null }]), []);
  const { toRect: _toRect, ...withoutTo } = layout();
  assert.notDeepEqual(issues([withoutTo]), []);
  assert.ok(issues([layout({ toRect: [120, 80, 2400, 300] })]).includes('layout_not_moved'));
  // toRect follows the rect rules
  assert.notDeepEqual(issues([layout({ toRect: [9000, 0, 2000, 300] })]), []);
  assert.notDeepEqual(issues([layout({ toRect: [0, 0, 0, 300] })]), []);
});

test('§17.3: one layout per target.id in a submission', () => {
  assert.ok(issues([layout(), layout({ id: 'a4', toRect: [0, 0, 2400, 300] })]).includes('duplicate_layout_target'));
  const other = layout({ id: 'a4', target: { kind: 'ui', id: 'hud/mp_bar' } });
  assert.deepEqual(issues([layout(), other]), []);
});

test('§17.3: host has a unit of 32 chars at most and four finite numbers on each side', () => {
  assert.notDeepEqual(issues([layout({ host: { unit: '', from: [1, 2, 3, 4], to: [1, 2, 3, 5] } })]), []);
  assert.notDeepEqual(issues([layout({ host: { unit: 'x'.repeat(33), from: [1, 2, 3, 4], to: [1, 2, 3, 5] } })]), []);
  assert.notDeepEqual(issues([{ ...layout(), host: { unit: 'px', from: [1, 2, 3], to: [1, 2, 3, 5] } }]), []);
  assert.notDeepEqual(issues([{ ...layout(), host: { unit: 'px', from: [1, 2, 3, 4], to: [1, 2, 3, Number.POSITIVE_INFINITY] } }]), []);
  assert.notDeepEqual(issues([{ ...layout(), host: { unit: 'px', from: [1, 2, 3, 4], to: [1, 2, 3, 5], extra: 1 } }]), []);
});

test('§17.4: the fragment line shows the host values when sent, otherwise the normalized ones', () => {
  assert.equal(annotationLine(layout(), 2), '3. [配置: HP Bar] (120, 80, 2400, 300) → (60, 60, 2400, 300) HP バーを左上へ寄せる');
  const withHost = layout({ host: { unit: 'px', from: [23, 9, 461, 32], to: [12, 6, 461, 32] } });
  assert.equal(annotationLine(withHost, 0), '1. [配置: HP Bar] (23, 9, 461, 32) → (12, 6, 461, 32) HP バーを左上へ寄せる');
  const unlabeled = layout({ target: { kind: 'ui', id: 'hud/hp_bar' } });
  assert.ok(annotationLine(unlabeled, 0).startsWith('1. [配置: hud/hp_bar] '));
  const body = revisionTaskFragmentContent({ ...submission(), annotations: [...submission().annotations, withHost] }, 'T1');
  assert.ok(body.split('\n').includes('3. [配置: HP Bar] (23, 9, 461, 32) → (12, 6, 461, 32) HP バーを左上へ寄せる'));
});

test('§17.4: Δx・Δy・Δw・Δh come from the same values as the line', () => {
  assert.deepEqual(layoutDelta(layout()), { dx: -60, dy: -20, dw: 0, dh: 0 });
  assert.deepEqual(layoutDelta(layout({ host: { unit: 'px', from: [23, 9, 461, 32], to: [12.5, 6, 470, 32] } })),
    { dx: -10.5, dy: -3, dw: 9, dh: 0 });
});

test('§17.4: kinds this build does not know are labelled その他 and keep only the note', () => {
  assert.equal(annotationKindLabel('layout'), '配置');
  assert.equal(annotationKindLabel('voice'), 'その他');
  const unknown = { id: 'a9', shotId: 's1', kind: 'voice', note: '音が大きい' } as unknown as LiveReviewAnnotation;
  assert.equal(annotationLine(unknown, 0), '1. [その他] 音が大きい');
});
