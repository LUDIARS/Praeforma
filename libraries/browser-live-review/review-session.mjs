/**
 * Review session (design §5.3, §6, §17.2) for the browser: the draft, the pending mark (a selection or a
 * pen group waiting for its note), shots and their captures, trial placements, and the submission.
 * No DOM: the UI calls these methods and re-renders on `onChange`.
 */
import { CLIENT_LIMITS, LIMITS } from './limits.mjs';
import { normalizeRect } from './geometry.mjs';
import { strokeToNormalized } from './simplify.mjs';
import {
  addPen, addSelect, addShot, createDraft, eraseAt, findShotFor, pruneShots, removeAnnotation, strokesFit, updateNote, upsertLayout,
} from './annotations.mjs';
import { buildSubmission, serializeSubmission, uuidV4 } from './submission.mjs';
import { bytesToBase64, encodeShotImage, fitImagesToBudget } from './image.mjs';

const withTimeout = (promise, ms) => new Promise((resolve) => {
  const timer = setTimeout(() => resolve(null), ms);
  Promise.resolve(promise).then((value) => { clearTimeout(timer); resolve(value ?? null); }, () => { clearTimeout(timer); resolve(null); });
});

const sceneKey = (scene) => scene?.layoutId ?? scene?.frameId ?? scene?.name ?? '';

/**
 * @param {object} options
 * @param {object} options.host      app host (all members optional)
 * @param {object} options.pause     createPauseControl(host)
 * @param {object} options.app       app info for the body
 * @param {() => object} options.viewport   current viewport `{ x, y, width, height, scale }` (client px)
 * @param {() => object | undefined} options.scene
 * @param {object} options.sender    createSender(...)
 * @param {() => void} options.onChange
 */
export function createReviewSession({ host, pause, app, viewport, scene, sender, onChange }) {
  let draft = createDraft();
  let pending = null;
  let layoutVersion = 0;
  let message = '';
  const captures = new Map(); // shot id → Promise<source | null>
  const origins = new Map(); // target id → { rect (client px), hostFrom, hostUnit }
  const overrides = new Map(); // `${scene}\u0000${target id}` → boundary
  let capturing = 0;

  const changed = () => onChange?.();
  const say = (text) => { message = text; changed(); };

  function startCapture(shotId) {
    if (typeof host.capture !== 'function') {
      captures.set(shotId, Promise.resolve(null));
      return;
    }
    capturing += 1;
    let request;
    try {
      request = host.capture();
    } catch {
      request = null;
    }
    const done = withTimeout(request, CLIENT_LIMITS.captureTimeoutMs).finally(() => {
      capturing -= 1;
      changed();
    });
    captures.set(shotId, done);
  }

  function shotRecord(layout) {
    const view = viewport();
    const currentScene = scene();
    return {
      scene: currentScene && Object.keys(currentScene).length > 0 ? currentScene : undefined,
      viewport: { width: Math.max(1, Math.round(view.width)), height: Math.max(1, Math.round(view.height)), scale: view.scale > 0 ? Math.min(16, view.scale) : 1 },
      paused: pause.paused,
      pauseEpoch: pause.paused ? pause.epoch : null,
      layoutVersion,
      layout,
    };
  }

  /** Shot for a new mark (§6.3); creates it and starts the capture when needed. Null at the 8-shot limit. */
  function shotFor(layout) {
    const existing = findShotFor(draft, { paused: pause.paused, pauseEpoch: pause.epoch, layout, layoutVersion });
    if (existing) return existing;
    const added = addShot(draft, shotRecord(layout));
    if (!added) {
      say(`ショットが上限 (${LIMITS.shots}) に達しました。提出してください`);
      return null;
    }
    draft = added.draft;
    startCapture(added.shotId);
    return added.shotId;
  }

  function prune() {
    draft = pruneShots(draft);
    for (const id of captures.keys()) if (!draft.shots.some((shot) => shot.id === id)) captures.delete(id);
  }

  function toNormalized(rect) {
    return normalizeRect(rect, viewport());
  }

  function revertTarget(targetId) {
    for (const [key, boundary] of overrides) {
      if (key.endsWith(`\u0000${targetId}`)) {
        try {
          host.layout?.revert(boundary);
        } catch {
          // keep going: the override list is cleared either way
        }
        overrides.delete(key);
      }
    }
    origins.delete(targetId);
  }

  return {
    get draft() { return draft; },
    get pending() { return pending; },
    get message() { return message; },
    get capturing() { return capturing > 0; },
    get trialCount() { return overrides.size; },
    setMessage: say,

    // ── selection / pen ────────────────────────────────────────────────
    /** Start (or replace) a pending selection. Returns false when no shot can be added. */
    startSelect(boundary, rect, note = '') {
      const normalized = toNormalized(rect);
      if (!normalized) return false;
      const shotId = shotFor(false);
      if (!shotId) {
        prune();
        return false;
      }
      pending = { kind: 'select', shotId, rect, normalized, target: boundary ? boundary.target : null, note };
      changed();
      return true;
    },
    /** Widen the pending selection to another boundary (same shot). */
    updateSelect(boundary) {
      if (pending?.kind !== 'select') return;
      const normalized = toNormalized(boundary.rect);
      if (!normalized) return;
      pending = { ...pending, rect: boundary.rect, normalized, target: boundary.target };
      changed();
    },
    /** Add a stroke (client px) to the pending pen group; returns false when a limit is reached. */
    addPenStroke(pointsPx) {
      const stroke = strokeToNormalized(pointsPx, viewport());
      if (!stroke) return false;
      if (pending && pending.kind !== 'pen') return false;
      const strokes = pending ? [...pending.strokes, stroke] : [stroke];
      if (strokes.length > LIMITS.strokesPerAnnotation || !strokesFit(draft, strokes)) {
        say('線の数が上限に達しました。注釈を確定するか提出してください');
        return false;
      }
      if (!pending) {
        const shotId = shotFor(false);
        if (!shotId) return false;
        pending = { kind: 'pen', shotId, strokes: [], strokesPx: [] };
      }
      pending = { ...pending, strokes, strokesPx: [...pending.strokesPx, pointsPx] };
      changed();
      return true;
    },
    /** Confirm the pending mark with its note. Returns the new annotation id or null. */
    commitPending(note = '') {
      const current = pending;
      pending = null;
      if (!current) return null;
      const result = current.kind === 'select'
        ? addSelect(draft, { shotId: current.shotId, rect: current.normalized, target: current.target ?? undefined, note })
        : addPen(draft, { shotId: current.shotId, strokes: current.strokes, note });
      if (!result) {
        prune();
        say(`指摘が上限 (${LIMITS.annotations}) に達しました。提出してください`);
        return null;
      }
      draft = result.draft;
      message = '';
      changed();
      return result.id;
    },
    cancelPending() {
      if (!pending) return;
      pending = null;
      prune();
      changed();
    },

    // ── list / eraser ───────────────────────────────────────────────────
    updateNote(id, note) {
      draft = updateNote(draft, id, note);
      changed();
    },
    /** Delete one annotation; a layout annotation is reverted first (§17.2「元に戻す」). */
    remove(id) {
      const result = removeAnnotation(draft, id);
      if (!result.removed) return null;
      if (result.removed.kind === 'layout') revertTarget(result.removed.target.id);
      draft = result.draft;
      prune();
      changed();
      return result.removed;
    },
    erase(x, y, radius) {
      const result = eraseAt(draft, x, y, viewport(), radius);
      if (!result.changed) return [];
      for (const item of result.reverted) revertTarget(item.target.id);
      draft = result.draft;
      prune();
      changed();
      return result.reverted.map((item) => item.target.id);
    },

    // ── layout (§17.2) ──────────────────────────────────────────────────
    layoutAvailable: Boolean(host.layout),
    layoutEditable(boundary) {
      if (!host.layout || !boundary?.target?.id) return false;
      try {
        return Boolean(host.layout.editable(boundary));
      } catch {
        return false;
      }
    },
    /** Current client rect of a part (the last applied rect when it was moved). */
    layoutCurrentRect(boundary) {
      return boundary.rect;
    },
    /** Live apply. Returns true when the host accepted (EG-LR-10: false keeps the previous position). */
    layoutApply(boundary, rect) {
      const id = boundary.target.id;
      if (!origins.has(id)) origins.set(id, { rect: { ...boundary.rect }, hostFrom: boundary.hostRect, hostUnit: boundary.hostUnit });
      let result;
      try {
        result = host.layout.apply(boundary, rect);
      } catch {
        result = null;
      }
      if (!result) return false;
      overrides.set(`${sceneKey(scene())}\u0000${id}`, boundary);
      const origin = origins.get(id);
      origin.hostTo = result.rect;
      origin.unit = result.unit;
      if (!origin.hostFrom && result.unit === 'css-px') origin.hostFrom = [origin.rect.x, origin.rect.y, origin.rect.width, origin.rect.height];
      layoutVersion += 1;
      changed();
      return true;
    },
    /** Commit the current position as a layout annotation (EG-LR-12) and retake the layout shot. */
    layoutCommit(boundary, rect) {
      const id = boundary.target.id;
      const origin = origins.get(id);
      if (!origin) return { action: 'unchanged' };
      const from = toNormalized(origin.rect);
      const to = toNormalized(rect);
      if (!from || !to) return { action: 'unchanged' };
      const shotId = shotFor(true);
      if (!shotId) return { action: 'unchanged' };
      const unit = origin.unit ?? origin.hostUnit;
      const hostRects = unit && origin.hostFrom && origin.hostTo ? { unit: String(unit).slice(0, 32), from: origin.hostFrom, to: origin.hostTo } : undefined;
      const result = upsertLayout(draft, { shotId, target: boundary.target, rect: from, toRect: to, host: hostRects });
      if (!result) {
        say(`指摘が上限 (${LIMITS.annotations}) に達しました。提出してください`);
        return { action: 'unchanged' };
      }
      draft = result.draft;
      if (result.action === 'removed') revertTarget(id);
      if (draft.shots.some((shot) => shot.id === shotId)) startCapture(shotId);
      prune();
      changed();
      return result;
    },
    /** Remove every trial placement and the layout annotations (「全部元に戻す」). */
    revertAll() {
      for (const boundary of overrides.values()) {
        try {
          host.layout?.revert(boundary);
        } catch {
          // continue with the rest
        }
      }
      overrides.clear();
      origins.clear();
      draft = { ...draft, annotations: draft.annotations.filter((item) => item.kind !== 'layout') };
      prune();
      changed();
    },
    /** 破棄: drop every annotation and trial placement (EG-LR-6: only after the confirmation). */
    discard() {
      pending = null;
      draft = createDraft();
      captures.clear();
      this.revertAll();
    },

    // ── submission ──────────────────────────────────────────────────────
    /** Build the fixed body: wait for captures, burn in marks, JPEG, image budget, serialize. */
    async prepareSubmission() {
      const current = draft;
      const sources = await Promise.all(current.shots.map((shot) => captures.get(shot.id) ?? Promise.resolve(null)));
      const encoded = await Promise.all(current.shots.map((shot, index) => {
        const marks = current.annotations.map((annotation, position) => ({ number: position + 1, annotation })).filter(({ annotation }) => annotation.shotId === shot.id);
        return encodeShotImage(sources[index], marks);
      }));
      const keep = fitImagesToBudget(encoded.map((item) => (item ? item.bytes.length : null)));
      const images = {};
      current.shots.forEach((shot, index) => {
        if (keep[index] && encoded[index]) images[shot.id] = { contentType: encoded[index].contentType, dataBase64: bytesToBase64(encoded[index].bytes) };
      });
      const clientSubmissionId = uuidV4();
      const body = buildSubmission({ clientSubmissionId, createdAt: new Date().toISOString(), app, shots: current.shots, annotations: current.annotations, images });
      return { clientSubmissionId, bytes: serializeSubmission(body), draft: current };
    },
    /** Store and send. On success the draft is cleared; trial placements stay (§17.2). */
    async submit() {
      if (pending) this.commitPending(pending.note ?? '');
      if (draft.annotations.length === 0) return { outcome: 'empty' };
      const prepared = await this.prepareSubmission();
      const admission = await sender.admission(prepared.bytes.byteLength);
      if (!admission.ok) return { outcome: 'rejected', reason: admission.reason };
      if (draft === prepared.draft) {
        draft = createDraft();
        captures.clear();
      }
      changed();
      return sender.submit(prepared.clientSubmissionId, prepared.bytes);
    },
    dispose() {
      for (const boundary of overrides.values()) {
        try {
          host.layout?.revert(boundary);
        } catch {
          // page is going away
        }
      }
      overrides.clear();
    },
  };
}
