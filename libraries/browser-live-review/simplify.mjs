/**
 * Pen strokes (design §6.3): Ramer–Douglas–Peucker with a 1.5 px tolerance at capture time,
 * at most 512 points per stroke, stored as flat `[x0, y0, x1, y1, …]` normalized integers.
 */
import { CLIENT_LIMITS } from './limits.mjs';
import { distanceToSegment, normalizePoint } from './geometry.mjs';

/**
 * Simplify a flat px polyline. The result is a subsequence of the input points that keeps both ends.
 * Iterative (no recursion depth limit for long strokes).
 */
export function simplifyStroke(points, tolerance = CLIENT_LIMITS.simplifyTolerancePx) {
  const count = Math.floor(points.length / 2);
  if (count <= 2) return points.slice(0, count * 2);
  const keep = new Uint8Array(count);
  keep[0] = 1;
  keep[count - 1] = 1;
  const stack = [[0, count - 1]];
  while (stack.length > 0) {
    const [first, last] = stack.pop();
    let farthest = -1;
    let farthestDistance = tolerance;
    for (let index = first + 1; index < last; index += 1) {
      const distance = distanceToSegment(points[index * 2], points[index * 2 + 1],
        points[first * 2], points[first * 2 + 1], points[last * 2], points[last * 2 + 1]);
      if (distance > farthestDistance) {
        farthest = index;
        farthestDistance = distance;
      }
    }
    if (farthest >= 0) {
      keep[farthest] = 1;
      stack.push([first, farthest], [farthest, last]);
    }
  }
  const result = [];
  for (let index = 0; index < count; index += 1) {
    if (keep[index]) result.push(points[index * 2], points[index * 2 + 1]);
  }
  return result;
}

/** Thin a flat polyline to at most `maxPoints` points, keeping both ends and spacing the rest evenly. */
export function capStroke(points, maxPoints = CLIENT_LIMITS.strokePointsMax) {
  const count = Math.floor(points.length / 2);
  if (count <= maxPoints) return points.slice(0, count * 2);
  const result = [];
  for (let slot = 0; slot < maxPoints; slot += 1) {
    const index = Math.round((slot * (count - 1)) / (maxPoints - 1));
    result.push(points[index * 2], points[index * 2 + 1]);
  }
  return result;
}

/**
 * Client px polyline → normalized stroke ready for the contract: simplified, capped, consecutive
 * duplicates removed, and at least 2 points (a tap becomes a zero-length segment). Empty input → null.
 */
export function strokeToNormalized(pointsPx, viewport, tolerance = CLIENT_LIMITS.simplifyTolerancePx) {
  if (pointsPx.length < 2) return null;
  const simplified = capStroke(simplifyStroke(pointsPx, tolerance));
  const result = [];
  for (let index = 0; index + 1 < simplified.length; index += 2) {
    const [x, y] = normalizePoint(simplified[index], simplified[index + 1], viewport);
    const length = result.length;
    if (length >= 2 && result[length - 2] === x && result[length - 1] === y) continue;
    result.push(x, y);
  }
  if (result.length === 2) result.push(result[0], result[1]);
  return result;
}
