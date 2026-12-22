/**
 * Shot images (design §6.3, §17.2): burn the shot's marks into the captured frame, encode a JPEG with
 * the long edge ≤ 1280 px at quality 80; above 1 MiB halve the long edge once, then give up (no image).
 * The submission keeps at most 4 MiB of images, dropping from the last shot.
 */
import { CLIENT_LIMITS, LIMITS } from './limits.mjs';

/** Which images to keep (by index) so that the total stays within `budget`; later shots are dropped first. */
export function fitImagesToBudget(sizes, budget = LIMITS.imagesBytesPerSubmission) {
  const keep = sizes.map((size) => size !== null && size !== undefined);
  let total = sizes.reduce((sum, size, index) => sum + (keep[index] ? size : 0), 0);
  for (let index = sizes.length - 1; index >= 0 && total > budget; index -= 1) {
    if (!keep[index]) continue;
    keep[index] = false;
    total -= sizes[index];
  }
  return keep;
}

/** Base64 of bytes (chunked to stay under the argument limit of String.fromCharCode). */
export function bytesToBase64(bytes) {
  let binary = '';
  for (let offset = 0; offset < bytes.length; offset += 0x8000) {
    binary += String.fromCharCode(...bytes.subarray(offset, offset + 0x8000));
  }
  return btoa(binary);
}

/** Scaled size with the long edge at most `longEdge`. */
export function fitSize(width, height, longEdge) {
  const scale = Math.min(1, longEdge / Math.max(width, height));
  return { width: Math.max(1, Math.round(width * scale)), height: Math.max(1, Math.round(height * scale)) };
}

async function toDrawable(source) {
  if (typeof Blob !== 'undefined' && source instanceof Blob) return createImageBitmap(source);
  return source;
}

const MARK_COLOR = '#e5243b';

function drawNumber(context, label, x, y, scale) {
  const radius = 9 * scale;
  context.fillStyle = MARK_COLOR;
  context.beginPath();
  context.arc(x, y, radius, 0, Math.PI * 2);
  context.fill();
  context.fillStyle = '#ffffff';
  context.font = `bold ${Math.round(11 * scale)}px sans-serif`;
  context.textAlign = 'center';
  context.textBaseline = 'middle';
  context.fillText(label, x, y);
}

function drawArrow(context, fromX, fromY, toX, toY, scale) {
  const angle = Math.atan2(toY - fromY, toX - fromX);
  const head = 10 * scale;
  context.beginPath();
  context.moveTo(fromX, fromY);
  context.lineTo(toX, toY);
  context.lineTo(toX - head * Math.cos(angle - 0.4), toY - head * Math.sin(angle - 0.4));
  context.moveTo(toX, toY);
  context.lineTo(toX - head * Math.cos(angle + 0.4), toY - head * Math.sin(angle + 0.4));
  context.stroke();
}

/**
 * Draw marks on a context of `width` × `height` px. `marks` is `[{ number, annotation }]` with normalized
 * coordinates: select = frame, pen = strokes, layout = dashed before / solid after / arrow (§17.2).
 */
export function drawMarks(context, marks, width, height) {
  const sx = width / LIMITS.coordMax;
  const sy = height / LIMITS.coordMax;
  const scale = Math.max(1, Math.max(width, height) / 1280);
  context.save();
  context.strokeStyle = MARK_COLOR;
  context.lineWidth = 3 * scale;
  context.lineJoin = 'round';
  context.lineCap = 'round';
  for (const { number, annotation } of marks) {
    const label = String(number);
    if (annotation.kind === 'pen') {
      for (const stroke of annotation.strokes) {
        context.beginPath();
        context.moveTo(stroke[0] * sx, stroke[1] * sy);
        for (let index = 2; index + 1 < stroke.length; index += 2) context.lineTo(stroke[index] * sx, stroke[index + 1] * sy);
        context.stroke();
      }
      const first = annotation.strokes[0];
      drawNumber(context, label, first[0] * sx, first[1] * sy, scale);
      continue;
    }
    if (annotation.kind === 'layout') {
      const [fx, fy, fw, fh] = annotation.rect;
      const [tx, ty, tw, th] = annotation.toRect;
      context.setLineDash([8 * scale, 6 * scale]);
      context.strokeRect(fx * sx, fy * sy, fw * sx, fh * sy);
      context.setLineDash([]);
      context.strokeRect(tx * sx, ty * sy, tw * sx, th * sy);
      drawArrow(context, (fx + fw / 2) * sx, (fy + fh / 2) * sy, (tx + tw / 2) * sx, (ty + th / 2) * sy, scale);
      drawNumber(context, label, tx * sx, ty * sy, scale);
      continue;
    }
    const [x, y, w, h] = annotation.rect;
    context.strokeRect(x * sx, y * sy, w * sx, h * sy);
    drawNumber(context, label, x * sx, y * sy, scale);
  }
  context.restore();
}

function canvasToBlob(canvas, quality) {
  if (typeof canvas.convertToBlob === 'function') return canvas.convertToBlob({ type: 'image/jpeg', quality });
  return new Promise((resolve) => canvas.toBlob(resolve, 'image/jpeg', quality));
}

function makeCanvas(width, height) {
  if (typeof OffscreenCanvas !== 'undefined') return new OffscreenCanvas(width, height);
  const canvas = document.createElement('canvas');
  canvas.width = width;
  canvas.height = height;
  return canvas;
}

async function encodeAt(drawable, marks, longEdge) {
  const size = fitSize(drawable.width, drawable.height, longEdge);
  const canvas = makeCanvas(size.width, size.height);
  const context = canvas.getContext('2d');
  context.drawImage(drawable, 0, 0, size.width, size.height);
  drawMarks(context, marks, size.width, size.height);
  const blob = await canvasToBlob(canvas, CLIENT_LIMITS.jpegQuality);
  return blob ? new Uint8Array(await blob.arrayBuffer()) : null;
}

/**
 * Captured frame (Blob or canvas) + marks → `{ contentType: 'image/jpeg', bytes }`, or null when the frame
 * cannot be read or stays above 1 MiB after halving once.
 */
export async function encodeShotImage(source, marks) {
  if (!source) return null;
  try {
    const drawable = await toDrawable(source);
    if (!(drawable.width > 0) || !(drawable.height > 0)) return null;
    let bytes = await encodeAt(drawable, marks, CLIENT_LIMITS.imageLongEdge);
    if (bytes && bytes.length > LIMITS.imageBytes) bytes = await encodeAt(drawable, marks, CLIENT_LIMITS.imageLongEdge / 2);
    if (!bytes || bytes.length > LIMITS.imageBytes) return null;
    return { contentType: 'image/jpeg', bytes };
  } catch {
    return null;
  }
}
