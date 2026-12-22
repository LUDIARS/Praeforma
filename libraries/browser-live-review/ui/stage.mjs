/**
 * Redline surface (design §6.2): a full-window layer inside the Shadow DOM that takes every pointer, wheel
 * and key event while the redline mode is on (EG-LR-4) and draws the marks. Tool logic lives in tools/;
 * the stage forwards events to the active tool and redraws when asked.
 */
import { h } from './dom.mjs';
import { denormalizePoint, denormalizeRect } from '../geometry.mjs';

const RED = '#e5243b';
const BLUE = '#1f6feb';

function strokePolyline(context, points) {
  if (points.length < 2) return;
  context.beginPath();
  context.moveTo(points[0], points[1]);
  for (let index = 2; index + 1 < points.length; index += 2) context.lineTo(points[index], points[index + 1]);
  context.stroke();
}

function badge(context, label, x, y) {
  context.save();
  context.fillStyle = RED;
  context.beginPath();
  context.arc(x, y, 9, 0, Math.PI * 2);
  context.fill();
  context.fillStyle = '#fff';
  context.font = 'bold 11px sans-serif';
  context.textAlign = 'center';
  context.textBaseline = 'middle';
  context.fillText(label, x, y);
  context.restore();
}

function drawAnnotation(context, annotation, number, viewport) {
  context.strokeStyle = RED;
  context.lineWidth = 2;
  if (annotation.kind === 'pen') {
    for (const stroke of annotation.strokes) {
      const points = [];
      for (let index = 0; index + 1 < stroke.length; index += 2) points.push(...denormalizePoint(stroke[index], stroke[index + 1], viewport));
      strokePolyline(context, points);
    }
    const [x, y] = denormalizePoint(annotation.strokes[0][0], annotation.strokes[0][1], viewport);
    badge(context, String(number), x, y);
    return;
  }
  if (annotation.kind === 'layout') {
    const from = denormalizeRect(annotation.rect, viewport);
    const to = denormalizeRect(annotation.toRect, viewport);
    context.setLineDash([6, 4]);
    context.strokeRect(from.x, from.y, from.width, from.height);
    context.setLineDash([]);
    context.strokeRect(to.x, to.y, to.width, to.height);
    badge(context, String(number), to.x, to.y);
    return;
  }
  const rect = denormalizeRect(annotation.rect, viewport);
  context.strokeRect(rect.x, rect.y, rect.width, rect.height);
  badge(context, String(number), rect.x, rect.y);
}

/** Draw the overlay of the active tool: `{ hover, freeRect, strokes, live, selection: { rect, handles } }` in client px. */
function drawOverlay(context, overlay) {
  if (!overlay) return;
  if (overlay.hover) {
    context.save();
    context.strokeStyle = BLUE;
    context.lineWidth = 2;
    context.setLineDash([4, 3]);
    context.fillStyle = 'rgba(31,111,235,0.12)';
    const { x, y, width, height } = overlay.hover;
    context.fillRect(x, y, width, height);
    context.strokeRect(x, y, width, height);
    context.restore();
  }
  context.strokeStyle = RED;
  context.lineWidth = 2;
  if (overlay.freeRect) {
    const { x, y, width, height } = overlay.freeRect;
    context.strokeRect(x, y, width, height);
  }
  context.lineWidth = 3;
  context.lineCap = 'round';
  context.lineJoin = 'round';
  for (const points of overlay.strokes ?? []) strokePolyline(context, points);
  if (overlay.live) strokePolyline(context, overlay.live);
  if (overlay.selection) {
    const { rect, handles, refused } = overlay.selection;
    context.strokeStyle = refused ? '#9da7b3' : BLUE;
    context.lineWidth = 2;
    context.setLineDash([]);
    context.strokeRect(rect.x, rect.y, rect.width, rect.height);
    context.fillStyle = '#fff';
    for (const handle of handles ?? []) {
      context.fillRect(handle.x - 4, handle.y - 4, 8, 8);
      context.strokeRect(handle.x - 4, handle.y - 4, 8, 8);
    }
  }
  if (overlay.cursor) {
    context.strokeStyle = RED;
    context.lineWidth = 1;
    context.beginPath();
    context.arc(overlay.cursor.x, overlay.cursor.y, overlay.cursor.radius, 0, Math.PI * 2);
    context.stroke();
  }
}

/**
 * @param {object} options
 * @param {() => object | null} options.tool       active tool ({ down, move, up, wheel, key, overlay })
 * @param {() => { annotations, viewport }} options.marks
 */
export function createStage({ tool, marks }) {
  const canvas = h('canvas');
  const element = h('div', { className: 'stage', hidden: true, tabindex: '-1' }, [canvas]);
  let frame = 0;

  function pointer(event) {
    return { x: event.clientX, y: event.clientY, shift: event.shiftKey, buttons: event.buttons, id: event.pointerId };
  }

  element.addEventListener('pointerdown', (event) => {
    if (event.button !== 0) return;
    event.preventDefault();
    element.focus({ preventScroll: true });
    element.setPointerCapture?.(event.pointerId);
    tool()?.down?.(pointer(event));
  });
  element.addEventListener('pointermove', (event) => tool()?.move?.(pointer(event)));
  element.addEventListener('pointerup', (event) => {
    if (event.button !== 0) return;
    element.releasePointerCapture?.(event.pointerId);
    tool()?.up?.(pointer(event));
  });
  element.addEventListener('pointercancel', () => tool()?.cancel?.());
  element.addEventListener('wheel', (event) => {
    event.preventDefault();
    tool()?.wheel?.({ x: event.clientX, y: event.clientY, deltaY: event.deltaY });
  }, { passive: false });
  element.addEventListener('keydown', (event) => {
    if (tool()?.key?.({ key: event.key, shift: event.shiftKey })) event.preventDefault();
  });
  element.addEventListener('contextmenu', (event) => event.preventDefault());

  function draw() {
    frame = 0;
    const ratio = globalThis.devicePixelRatio || 1;
    const width = globalThis.innerWidth;
    const height = globalThis.innerHeight;
    if (canvas.width !== Math.round(width * ratio) || canvas.height !== Math.round(height * ratio)) {
      canvas.width = Math.round(width * ratio);
      canvas.height = Math.round(height * ratio);
    }
    const context = canvas.getContext('2d');
    context.setTransform(ratio, 0, 0, ratio, 0, 0);
    context.clearRect(0, 0, width, height);
    const { annotations, viewport } = marks();
    context.save();
    annotations.forEach((annotation, index) => drawAnnotation(context, annotation, index + 1, viewport));
    context.restore();
    context.save();
    drawOverlay(context, tool()?.overlay?.());
    context.restore();
  }

  const onResize = () => requestDraw();
  function requestDraw() {
    if (element.hidden || frame) return;
    frame = globalThis.requestAnimationFrame(draw);
  }

  return {
    element,
    setVisible(visible, toolName) {
      element.hidden = !visible;
      element.dataset.tool = toolName ?? '';
      if (visible) {
        globalThis.addEventListener('resize', onResize);
        element.focus({ preventScroll: true });
        requestDraw();
      } else {
        globalThis.removeEventListener('resize', onResize);
      }
    },
    setTool(toolName) { element.dataset.tool = toolName; },
    requestDraw,
    focus() { element.focus({ preventScroll: true }); },
    dispose() {
      globalThis.removeEventListener('resize', onResize);
      if (frame) globalThis.cancelAnimationFrame(frame);
    },
  };
}
