/**
 * The `pf-live-review/1` body (design §7, §17.3). The body is fixed once (UUID and bytes) and the same
 * bytes are stored and resent (EG-LR-3, PF-LR-1); nothing here rebuilds JSON for a resend.
 */
import { LIMITS } from './limits.mjs';
import { strokeTotals } from './annotations.mjs';

export const LIVE_REVIEW_SCHEMA = 'pf-live-review/1';
const ENGINES = new Set(['ergo', 'web', 'unity', 'other']);

/** UUID v4 from the platform's random source. */
export function uuidV4(cryptoApi = globalThis.crypto) {
  if (typeof cryptoApi?.randomUUID === 'function') return cryptoApi.randomUUID();
  const bytes = new Uint8Array(16);
  cryptoApi.getRandomValues(bytes);
  bytes[6] = (bytes[6] & 0x0f) | 0x40;
  bytes[8] = (bytes[8] & 0x3f) | 0x80;
  const hex = Array.from(bytes, (byte) => byte.toString(16).padStart(2, '0')).join('');
  return `${hex.slice(0, 8)}-${hex.slice(8, 12)}-${hex.slice(12, 16)}-${hex.slice(16, 20)}-${hex.slice(20)}`;
}

/** `app` of the contract: name required, platform lowercased (default `web`), engine one of the four (default `web`). */
export function normalizeApp(app) {
  const name = String(app?.name ?? '').trim().slice(0, 128);
  if (!name) throw new Error('Praeforma live review: app.name is required');
  const platform = String(app?.platform ?? 'web').toLowerCase().replace(/[^a-z0-9._-]/g, '').slice(0, 32) || 'web';
  const engine = ENGINES.has(app?.engine) ? app.engine : 'web';
  const result = { name, platform, engine };
  if (app?.build) result.build = String(app.build).slice(0, 128);
  return result;
}

function contractShot(shot, image) {
  const result = { id: shot.id };
  if (shot.scene && Object.keys(shot.scene).length > 0) result.scene = shot.scene;
  result.viewport = shot.viewport;
  if (Number.isInteger(shot.frame) && shot.frame >= 0) result.frame = shot.frame;
  if (Number.isFinite(shot.worldTime) && shot.worldTime >= 0) result.worldTime = shot.worldTime;
  if (typeof shot.paused === 'boolean') result.paused = shot.paused;
  if (image) result.image = image;
  return result;
}

function contractAnnotation(item) {
  const base = { id: item.id, shotId: item.shotId, kind: item.kind, note: item.note ?? '' };
  if (item.kind === 'select') return { ...base, rect: item.rect, ...(item.target ? { target: item.target } : {}) };
  if (item.kind === 'pen') return { ...base, strokes: item.strokes };
  const host = item.host ? { host: item.host } : {};
  return { ...base, target: item.target, rect: item.rect, toRect: item.toRect, ...host };
}

/**
 * Build the contract object. `images` maps shot id → `{ contentType, dataBase64 }` (missing = no image).
 * Shots without annotations are left out. Throws when the draft breaks a count limit (the UI prevents it).
 */
export function buildSubmission({ clientSubmissionId, createdAt, app, shots, annotations, images = {} }) {
  if (annotations.length < 1 || annotations.length > LIMITS.annotations) throw new Error('annotation_count');
  const used = new Set(annotations.map((item) => item.shotId));
  const selected = shots.filter((shot) => used.has(shot.id));
  if (selected.length < 1 || selected.length > LIMITS.shots) throw new Error('shot_count');
  if (used.size !== selected.length) throw new Error('unknown_shot_id');
  const totals = strokeTotals(annotations);
  if (totals.strokes > LIMITS.strokesPerSubmission || totals.points > LIMITS.pointsPerSubmission) throw new Error('stroke_limit');
  return {
    schema: LIVE_REVIEW_SCHEMA,
    clientSubmissionId,
    createdAt,
    app: normalizeApp(app),
    shots: selected.map((shot) => contractShot(shot, images[shot.id])),
    annotations: annotations.map(contractAnnotation),
  };
}

/** JSON bytes of the body; throws `body_too_large` above 8 MiB. */
export function serializeSubmission(submission) {
  const bytes = new TextEncoder().encode(JSON.stringify(submission));
  if (bytes.length > LIMITS.bodyBytes) throw new Error('body_too_large');
  return bytes;
}
