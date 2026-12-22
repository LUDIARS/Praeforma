import { test } from 'node:test';
import assert from 'node:assert/strict';
import { canTransitionRevisionTask, REVISION_TASK_STATUSES, type RevisionTaskStatus } from '../../../../shared/live-review.ts';
import { planRevisionStatus } from '../revision-task-status.ts';
import { decideReplay } from '../revision-task-replay.ts';
import { fitImagesToStorage, type DecodedShotImage } from '../revision-task-images.ts';

const NOW = '2026-12-22T06:00:00.000Z';

test('PF-LR-3: the transition table', () => {
  const allowed = new Set(['open>in_progress', 'open>rejected', 'in_progress>resolved', 'in_progress>rejected',
    'in_progress>open', 'resolved>open', 'rejected>open']);
  for (const from of REVISION_TASK_STATUSES) {
    for (const to of REVISION_TASK_STATUSES) {
      assert.equal(canTransitionRevisionTask(from, to), allowed.has(`${from}>${to}`), `${from} -> ${to}`);
    }
  }
});

test('PF-LR-3: resolvedAt is set on resolved/rejected and cleared on open', () => {
  const at = (status: RevisionTaskStatus, resolvedAt: string | null = null) => ({ status, resolvedAt });
  assert.deepEqual(planRevisionStatus(at('open'), 'rejected', NOW), at('rejected', NOW));
  assert.deepEqual(planRevisionStatus(at('in_progress'), 'resolved', NOW), at('resolved', NOW));
  assert.deepEqual(planRevisionStatus(at('resolved', 'old'), 'open', NOW), at('open', null));
  assert.deepEqual(planRevisionStatus(at('open'), 'in_progress', NOW), at('in_progress', null));
  assert.equal(planRevisionStatus(at('open'), 'resolved', NOW), null);
  assert.equal(planRevisionStatus(at('resolved', 'old'), 'rejected', NOW), null);
  assert.equal(planRevisionStatus(at('rejected', 'old'), 'in_progress', NOW), null);
  // the same status, or no status, is not a transition
  assert.deepEqual(planRevisionStatus(at('resolved', 'old'), 'resolved', NOW), at('resolved', 'old'));
  assert.deepEqual(planRevisionStatus(at('in_progress'), undefined, NOW), at('in_progress', null));
});

test('PF-LR-1: a resend replays only with the same digest and author', () => {
  const stored = { payloadSha256: 'abc', createdBy: 'u1' };
  assert.equal(decideReplay(stored, 'abc', 'u1'), 'replay');
  assert.equal(decideReplay(stored, 'abd', 'u1'), 'conflict');
  assert.equal(decideReplay(stored, 'abc', 'u2'), 'conflict');
});

test('PF-LR §8.1: project image storage keeps all or none', () => {
  const image = (shotId: string, byteLength: number): DecodedShotImage => ({ shotId, contentType: 'image/jpeg', dataBase64: '', byteLength });
  const images = [image('s1', 40), image('s2', 60)];
  const kept = fitImagesToStorage(images, 900, 1000);
  assert.equal(kept.images, images); assert.equal(kept.dropped, false);
  const dropped = fitImagesToStorage(images, 901, 1000);
  assert.deepEqual(dropped.images, []); assert.equal(dropped.dropped, true);
  assert.deepEqual(fitImagesToStorage([], 5000, 1000), { images: [], dropped: false });
});
