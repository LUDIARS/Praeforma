/**
 * Layout tool (design §6.2, §17.2): click a movable boundary to get 8 handles; drag the body to move,
 * a handle to resize, arrow keys move by 1 px (Shift: 10 px). Every change is applied live through the
 * host; a refused apply keeps the previous position (EG-LR-10). Releasing (or a key move) commits.
 */
const HANDLES = ['nw', 'n', 'ne', 'e', 'se', 's', 'sw', 'w'];
const HANDLE_HIT_PX = 7;
const MIN_SIZE_PX = 4;

/** The 8 handle points of a client rect. */
export function handlePoints(rect) {
  const { x, y, width, height } = rect;
  const cx = x + width / 2;
  const cy = y + height / 2;
  const points = { nw: [x, y], n: [cx, y], ne: [x + width, y], e: [x + width, cy], se: [x + width, y + height], s: [cx, y + height], sw: [x, y + height], w: [x, cy] };
  return HANDLES.map((name) => ({ name, x: points[name][0], y: points[name][1] }));
}

/** Rect after dragging `handle` by (dx, dy); `move` moves the whole rect. Sizes stay ≥ 4 px. */
export function dragRect(rect, handle, dx, dy) {
  if (handle === 'move') return { ...rect, x: rect.x + dx, y: rect.y + dy };
  let { x, y, width, height } = rect;
  if (handle.includes('w')) {
    const right = x + width;
    x = Math.min(x + dx, right - MIN_SIZE_PX);
    width = right - x;
  }
  if (handle.includes('e')) width = Math.max(MIN_SIZE_PX, width + dx);
  if (handle.includes('n')) {
    const bottom = y + height;
    y = Math.min(y + dy, bottom - MIN_SIZE_PX);
    height = bottom - y;
  }
  if (handle.includes('s')) height = Math.max(MIN_SIZE_PX, height + dy);
  return { x, y, width, height };
}

const inside = (point, rect) => point.x >= rect.x && point.y >= rect.y && point.x <= rect.x + rect.width && point.y <= rect.y + rect.height;

export function createLayoutTool(ctx) {
  let selected = null; // { boundary, rect }
  let drag = null; // { handle, from: point, rect }
  let refused = false;

  function hitHandle(point) {
    if (!selected) return null;
    const handle = handlePoints(selected.rect).find((item) => Math.abs(item.x - point.x) <= HANDLE_HIT_PX && Math.abs(item.y - point.y) <= HANDLE_HIT_PX);
    if (handle) return handle.name;
    return inside(point, selected.rect) ? 'move' : null;
  }

  function applyTo(rect) {
    if (ctx.layoutApply(selected.boundary, rect)) {
      selected.rect = rect;
      refused = false;
      return true;
    }
    refused = true;
    return false;
  }

  return {
    down(point) {
      const handle = hitHandle(point);
      if (handle) {
        drag = { handle, from: point, rect: selected.rect, moved: false };
        return;
      }
      const boundary = ctx.boundariesAt(point.x, point.y)[0];
      selected = null;
      refused = false;
      if (!boundary) {
        ctx.redraw();
        return;
      }
      if (!ctx.layoutEditable(boundary)) {
        ctx.message('この部品は動かせません (アプリが配置の書き換えを許していません)');
        ctx.redraw();
        return;
      }
      selected = { boundary, rect: ctx.layoutCurrentRect(boundary) };
      drag = { handle: 'move', from: point, rect: selected.rect, moved: false };
      ctx.redraw();
    },
    move(point) {
      if (!drag || !selected || !(point.buttons & 1)) return;
      const next = dragRect(drag.rect, drag.handle, point.x - drag.from.x, point.y - drag.from.y);
      if (applyTo(next)) drag.moved = true;
      ctx.redraw();
    },
    up(point) {
      if (drag?.moved && selected) ctx.layoutCommit(selected.boundary, selected.rect, point);
      drag = null;
      ctx.redraw();
    },
    key(event) {
      if (!selected) return false;
      const step = event.shift ? 10 : 1;
      const delta = { ArrowLeft: [-step, 0], ArrowRight: [step, 0], ArrowUp: [0, -step], ArrowDown: [0, step] }[event.key];
      if (event.key === 'Escape') {
        selected = null;
        ctx.redraw();
        return true;
      }
      if (!delta) return false;
      if (applyTo(dragRect(selected.rect, 'move', delta[0], delta[1]))) {
        const rect = selected.rect;
        ctx.layoutCommit(selected.boundary, rect, { x: rect.x + rect.width, y: rect.y + rect.height });
      }
      ctx.redraw();
      return true;
    },
    cancel() {
      drag = null;
    },
    reset() {
      selected = null;
      drag = null;
      refused = false;
    },
    /** Forget the selection when its part was reverted elsewhere. */
    forget(targetId) {
      if (!targetId || selected?.boundary.target?.id === targetId) selected = null;
    },
    overlay() {
      if (!selected) return {};
      return { selection: { rect: selected.rect, handles: handlePoints(selected.rect), refused } };
    },
  };
}
