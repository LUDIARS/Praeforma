/**
 * Eraser (design §6.2): strokes touched while dragging disappear one by one; a selection disappears when
 * its frame is touched; a layout annotation is reverted and removed when its moved frame is touched.
 */
const RADIUS_PX = 8;

export function createEraserTool(ctx) {
  let active = false;
  let cursor = null;
  return {
    down(point) {
      active = true;
      ctx.erase(point.x, point.y, RADIUS_PX);
    },
    move(point) {
      cursor = { x: point.x, y: point.y, radius: RADIUS_PX };
      if (active && point.buttons & 1) ctx.erase(point.x, point.y, RADIUS_PX);
      ctx.redraw();
    },
    up() { active = false; },
    cancel() { active = false; },
    reset() {
      active = false;
      cursor = null;
    },
    overlay: () => ({ cursor }),
  };
}
