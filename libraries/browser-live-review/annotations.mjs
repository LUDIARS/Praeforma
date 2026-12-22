/**
 * The draft of one submission (design §6.2, §6.3, §17.2): shots and annotations, without DOM.
 * Coordinates are normalized integers (0..10000). Every function returns a new draft (no mutation),
 * so the UI can compare and the contracts can observe input and output.
 */
import { LIMITS } from './limits.mjs';
import { denormalizePoint, denormalizeRect, distanceToSegment, rectsEqual, touchesRectBorder } from './geometry.mjs';

export function createDraft() {
  return { shots: [], annotations: [], nextShot: 1, nextAnnotation: 1 };
}

const isLayout = (annotation) => annotation.kind === 'layout';

/**
 * Which shot a new annotation goes to (§6.3). Returns an existing shot id, or null when a new shot is needed.
 * - Paused: select / pen share one shot per pause (`pauseEpoch`), unless a layout was applied after that
 *   shot was taken (`layoutVersion`, §17.2: marks made after moving use the current screen).
 * - Paused layout annotations share one layout shot per pause.
 * - Running: every confirmed annotation gets its own shot.
 */
export function findShotFor(draft, { paused, pauseEpoch, layout, layoutVersion }) {
  if (!paused) return null;
  const shot = draft.shots.find((item) => item.pauseEpoch === pauseEpoch && item.layout === Boolean(layout)
    && (layout || item.layoutVersion === layoutVersion));
  return shot ? shot.id : null;
}

export const canAddShot = (draft) => draft.shots.length < LIMITS.shots;

/** Add a shot record (`scene`, `viewport`, `paused`, …). Returns `{ draft, shotId }`, or null at the 8-shot limit. */
export function addShot(draft, shot) {
  if (!canAddShot(draft)) return null;
  const id = `s${draft.nextShot}`;
  return {
    shotId: id,
    draft: { ...draft, nextShot: draft.nextShot + 1, shots: [...draft.shots, { ...shot, id, layout: Boolean(shot.layout) }] },
  };
}

/** Remove shots that no annotation refers to. */
export function pruneShots(draft) {
  const used = new Set(draft.annotations.map((item) => item.shotId));
  const shots = draft.shots.filter((shot) => used.has(shot.id));
  return shots.length === draft.shots.length ? draft : { ...draft, shots };
}

function pushAnnotation(draft, annotation) {
  if (draft.annotations.length >= LIMITS.annotations) return null;
  const id = `a${draft.nextAnnotation}`;
  return { draft: { ...draft, nextAnnotation: draft.nextAnnotation + 1, annotations: [...draft.annotations, { ...annotation, id }] }, id };
}

/** `kind: select` (target null for a free rectangle). */
export const addSelect = (draft, { shotId, rect, target, note = '' }) =>
  pushAnnotation(draft, { shotId, kind: 'select', note, rect, ...(target ? { target } : {}) });

/** `kind: pen` with 1..32 strokes; the strokes drawn before the note is confirmed become one annotation. */
export function addPen(draft, { shotId, strokes, note = '' }) {
  if (strokes.length === 0 || strokes.length > LIMITS.strokesPerAnnotation) return null;
  return pushAnnotation(draft, { shotId, kind: 'pen', note, strokes });
}

/** Totals over the draft (for the per-submission stroke and point limits). */
export function strokeTotals(annotations) {
  let strokes = 0;
  let points = 0;
  for (const item of annotations) {
    if (item.kind !== 'pen') continue;
    strokes += item.strokes.length;
    points += item.strokes.reduce((sum, line) => sum + line.length / 2, 0);
  }
  return { strokes, points };
}

/** True when `strokes` more pen strokes still fit in the submission limits. */
export function strokesFit(draft, strokes) {
  const totals = strokeTotals(draft.annotations);
  const added = strokes.reduce((sum, line) => sum + line.length / 2, 0);
  return totals.strokes + strokes.length <= LIMITS.strokesPerSubmission && totals.points + added <= LIMITS.pointsPerSubmission;
}

/**
 * EG-LR-12: one `layout` annotation per `target.id`. Moving the same part again keeps the first `rect`
 * (and `host.from`) and replaces `toRect` (and `host.to`); returning to the first position removes it.
 * Pure: returns `{ annotations, action, id }` with action `added` / `updated` / `removed` / `unchanged`.
 * `nextId` names a new annotation.
 */
export function upsertLayoutAnnotation(annotations, input, nextId) {
  const index = annotations.findIndex((item) => isLayout(item) && item.target?.id === input.target.id);
  if (index < 0) {
    if (rectsEqual(input.rect, input.toRect)) return { annotations, action: 'unchanged', id: null };
    const host = input.host ? { host: { ...input.host } } : {};
    const annotation = { id: nextId, shotId: input.shotId, kind: 'layout', note: input.note ?? '', target: input.target, rect: input.rect, toRect: input.toRect, ...host };
    return { annotations: [...annotations, annotation], action: 'added', id: nextId };
  }
  const existing = annotations[index];
  if (rectsEqual(existing.rect, input.toRect)) {
    return { annotations: annotations.filter((_, position) => position !== index), action: 'removed', id: existing.id };
  }
  const host = existing.host && input.host ? { host: { ...existing.host, to: input.host.to } } : existing.host ? { host: existing.host } : {};
  const updated = { ...existing, toRect: input.toRect, ...host };
  return { annotations: annotations.map((item, position) => (position === index ? updated : item)), action: 'updated', id: existing.id };
}

/** Apply `upsertLayoutAnnotation` to a draft. */
export function upsertLayout(draft, input) {
  if (!draft.annotations.some((item) => isLayout(item) && item.target?.id === input.target.id) && draft.annotations.length >= LIMITS.annotations) return null;
  const result = upsertLayoutAnnotation(draft.annotations, input, `a${draft.nextAnnotation}`);
  const nextAnnotation = result.action === 'added' ? draft.nextAnnotation + 1 : draft.nextAnnotation;
  return { draft: pruneShots({ ...draft, nextAnnotation, annotations: result.annotations }), action: result.action, id: result.id };
}

export function updateNote(draft, id, note) {
  return { ...draft, annotations: draft.annotations.map((item) => (item.id === id ? { ...item, note } : item)) };
}

/** Remove one annotation; returns `{ draft, removed }` (removed is the annotation, for `revert` of layout). */
export function removeAnnotation(draft, id) {
  const removed = draft.annotations.find((item) => item.id === id) ?? null;
  if (!removed) return { draft, removed: null };
  return { draft: pruneShots({ ...draft, annotations: draft.annotations.filter((item) => item.id !== id) }), removed };
}

function strokeTouches(stroke, px, py, viewport, radius) {
  const points = [];
  for (let index = 0; index + 1 < stroke.length; index += 2) points.push(denormalizePoint(stroke[index], stroke[index + 1], viewport));
  for (let index = 0; index + 1 < points.length; index += 1) {
    const [ax, ay] = points[index];
    const [bx, by] = points[index + 1];
    if (distanceToSegment(px, py, ax, ay, bx, by) <= radius) return true;
  }
  return false;
}

/**
 * Eraser (§6.2) at client point (px, py) with `radius` px: removes each touched pen stroke (an annotation
 * with 0 strokes disappears), a select annotation whose frame is touched, and a layout annotation whose
 * moved frame is touched. Returns `{ draft, changed, reverted }` where `reverted` lists the layout
 * annotations removed (the caller calls `revert` for them).
 */
export function eraseAt(draft, px, py, viewport, radius) {
  let changed = false;
  const reverted = [];
  const annotations = [];
  for (const item of draft.annotations) {
    if (item.kind === 'pen') {
      const strokes = item.strokes.filter((stroke) => !strokeTouches(stroke, px, py, viewport, radius));
      if (strokes.length !== item.strokes.length) changed = true;
      if (strokes.length > 0) annotations.push(strokes.length === item.strokes.length ? item : { ...item, strokes });
      continue;
    }
    const frame = denormalizeRect(item.kind === 'layout' ? item.toRect : item.rect, viewport);
    if (touchesRectBorder(px, py, frame, radius)) {
      changed = true;
      if (item.kind === 'layout') reverted.push(item);
      continue;
    }
    annotations.push(item);
  }
  if (!changed) return { draft, changed, reverted };
  return { draft: pruneShots({ ...draft, annotations }), changed, reverted };
}
