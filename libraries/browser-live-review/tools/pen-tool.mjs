/**
 * Red pen (design §6.2): drag to draw; every stroke drawn before the note is confirmed joins one
 * annotation (a cross of several strokes becomes 1 item). Points closer than 1 px are skipped while drawing;
 * the session simplifies (RDP 1.5 px) when the stroke ends.
 */
export function createPenTool(ctx) {
  let live = null;
  return {
    down(point) {
      live = [point.x, point.y];
      ctx.redraw();
    },
    move(point) {
      if (!live || !(point.buttons & 1)) return;
      const x = live[live.length - 2];
      const y = live[live.length - 1];
      if (Math.hypot(point.x - x, point.y - y) < 1) return;
      live.push(point.x, point.y);
      ctx.redraw();
    },
    up(point) {
      if (!live) return;
      const points = live;
      live = null;
      ctx.addPenStroke(points, point);
      ctx.redraw();
    },
    cancel() {
      live = null;
      ctx.redraw();
    },
    reset() { live = null; },
    overlay() {
      const pending = ctx.pending();
      return { strokes: pending?.kind === 'pen' ? pending.strokesPx : [], live };
    },
  };
}
