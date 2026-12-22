/**
 * Clever selection (design §6.2): highlight the innermost boundary under the pointer, click to confirm,
 * wheel or a second click on the same spot widens to the parent boundary; drag (or Shift) draws a free
 * rectangle (target null). Without boundaries only the free rectangle works.
 */
const DRAG_PX = 4;
const SAME_SPOT_PX = 4;

const near = (a, b, limit) => a && b && Math.hypot(a.x - b.x, a.y - b.y) <= limit;

function freeRect(a, b) {
  return { x: Math.min(a.x, b.x), y: Math.min(a.y, b.y), width: Math.abs(a.x - b.x), height: Math.abs(a.y - b.y) };
}

export function createSelectTool(ctx) {
  let boundaries = [];
  let level = 0;
  let hoverPoint = null;
  let start = null;
  let dragRect = null;
  let lastClick = null;

  function refresh(point) {
    if (!near(point, hoverPoint, SAME_SPOT_PX)) {
      boundaries = ctx.boundariesAt(point.x, point.y);
      level = 0;
      hoverPoint = point;
    }
  }

  return {
    down(point) {
      start = { ...point };
      dragRect = null;
    },
    move(point) {
      if (start && point.buttons & 1) {
        if (start.shift || !near(point, start, DRAG_PX)) dragRect = freeRect(start, point);
        ctx.redraw();
        return;
      }
      refresh(point);
      ctx.redraw();
    },
    up(point) {
      const began = start;
      start = null;
      if (dragRect) {
        const rect = dragRect;
        dragRect = null;
        lastClick = null;
        if (rect.width >= 2 && rect.height >= 2) ctx.startSelect(null, rect, point);
        ctx.redraw();
        return;
      }
      if (!began) return;
      const pending = ctx.pending();
      if (pending?.kind === 'select' && near(point, lastClick, SAME_SPOT_PX) && boundaries.length > level + 1) {
        level += 1;
        ctx.updateSelect(boundaries[level]);
        ctx.redraw();
        return;
      }
      refresh(point);
      lastClick = { ...point };
      const boundary = boundaries[level];
      if (boundary) ctx.startSelect(boundary, boundary.rect, point);
      ctx.redraw();
    },
    wheel(event) {
      refresh(event);
      if (boundaries.length === 0) return;
      level = Math.max(0, Math.min(boundaries.length - 1, level + (event.deltaY > 0 ? 1 : -1)));
      if (ctx.pending()?.kind === 'select' && near(event, lastClick, SAME_SPOT_PX)) ctx.updateSelect(boundaries[level]);
      ctx.redraw();
    },
    cancel() {
      start = null;
      dragRect = null;
      ctx.redraw();
    },
    reset() {
      boundaries = [];
      hoverPoint = null;
      lastClick = null;
    },
    overlay() {
      const pending = ctx.pending();
      const hover = dragRect ? null : pending?.kind === 'select' ? pending.rect : boundaries[level]?.rect ?? null;
      return { hover, freeRect: dragRect };
    },
  };
}
