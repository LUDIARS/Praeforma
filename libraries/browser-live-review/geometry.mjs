/**
 * Coordinates (design §6.3): annotations hold integers 0..10000 normalized to the app's drawing viewport.
 * A viewport here is `{ x, y, width, height }` in CSS px of the page (client coordinates).
 */
import { LIMITS } from './limits.mjs';

const MAX = LIMITS.coordMax;
const clamp = (value, low, high) => Math.min(high, Math.max(low, value));

/** One axis value in px → 0..10000 integer. */
export function toNormalized(value, size) {
  if (!Number.isFinite(value) || !(size > 0)) return 0;
  return clamp(Math.round((value / size) * MAX), 0, MAX);
}

/** Client point → `[x, y]` normalized to the viewport (clamped to its edges). */
export function normalizePoint(px, py, viewport) {
  return [toNormalized(px - viewport.x, viewport.width), toNormalized(py - viewport.y, viewport.height)];
}

/**
 * Client rect `{ x, y, width, height }` → `[x, y, w, h]` inside the viewport, or null when it does not
 * overlap the viewport. The result always has w > 0, h > 0, x + w ≤ 10000 and y + h ≤ 10000.
 */
export function normalizeRect(rect, viewport) {
  if (!rect || !viewport || !(viewport.width > 0) || !(viewport.height > 0)) return null;
  const values = [rect.x, rect.y, rect.width, rect.height];
  if (!values.every(Number.isFinite)) return null;
  const left = Math.max(rect.x, viewport.x);
  const top = Math.max(rect.y, viewport.y);
  const right = Math.min(rect.x + rect.width, viewport.x + viewport.width);
  const bottom = Math.min(rect.y + rect.height, viewport.y + viewport.height);
  if (!(right > left) || !(bottom > top)) return null;
  let x = toNormalized(left - viewport.x, viewport.width);
  let y = toNormalized(top - viewport.y, viewport.height);
  const x2 = toNormalized(right - viewport.x, viewport.width);
  const y2 = toNormalized(bottom - viewport.y, viewport.height);
  if (x >= MAX) x = MAX - 1;
  if (y >= MAX) y = MAX - 1;
  const w = clamp(x2 - x, 1, MAX - x);
  const h = clamp(y2 - y, 1, MAX - y);
  return [x, y, w, h];
}

/** `[x, y, w, h]` normalized → client rect. */
export function denormalizeRect(rect, viewport) {
  const [x, y, w, h] = rect;
  return {
    x: viewport.x + (x / MAX) * viewport.width,
    y: viewport.y + (y / MAX) * viewport.height,
    width: (w / MAX) * viewport.width,
    height: (h / MAX) * viewport.height,
  };
}

/** Normalized point → client point. */
export function denormalizePoint(x, y, viewport) {
  return [viewport.x + (x / MAX) * viewport.width, viewport.y + (y / MAX) * viewport.height];
}

export const rectsEqual = (a, b) => Array.isArray(a) && Array.isArray(b) && a.length === 4 && b.length === 4 && a.every((value, index) => value === b[index]);

/** Distance from point (px, py) to segment (ax, ay)-(bx, by). */
export function distanceToSegment(px, py, ax, ay, bx, by) {
  const dx = bx - ax;
  const dy = by - ay;
  const lengthSquared = dx * dx + dy * dy;
  const t = lengthSquared === 0 ? 0 : clamp(((px - ax) * dx + (py - ay) * dy) / lengthSquared, 0, 1);
  return Math.hypot(px - (ax + t * dx), py - (ay + t * dy));
}

/** True when the point is within `radius` of the rectangle's border (client px). */
export function touchesRectBorder(px, py, rect, radius) {
  const { x, y, width, height } = rect;
  const corners = [[x, y], [x + width, y], [x + width, y + height], [x, y + height]];
  return corners.some(([ax, ay], index) => {
    const [bx, by] = corners[(index + 1) % 4];
    return distanceToSegment(px, py, ax, ay, bx, by) <= radius;
  });
}

export const pointInRect = (px, py, rect) => px >= rect.x && py >= rect.y && px <= rect.x + rect.width && py <= rect.y + rect.height;
