/**
 * Element-shaped fakes for the browser live review library tests (no DOM library in this repo).
 * They implement only what the library reads: tagName, getAttribute, parentElement, children, childNodes,
 * style (getPropertyValue / getPropertyPriority / setProperty / removeProperty) and getBoundingClientRect.
 */

export interface FakeNode { nodeType: number; nodeValue?: string; parentElement: FakeElement | null }

export class FakeStyle {
  private values = new Map<string, { value: string; priority: string }>();
  constructor(initial: Record<string, string> = {}) {
    for (const [name, value] of Object.entries(initial)) this.values.set(name, { value, priority: '' });
  }
  getPropertyValue(name: string): string { return this.values.get(name)?.value ?? ''; }
  getPropertyPriority(name: string): string { return this.values.get(name)?.priority ?? ''; }
  setProperty(name: string, value: string, priority = ''): void { this.values.set(name, { value, priority }); }
  removeProperty(name: string): void { this.values.delete(name); }
  has(name: string): boolean { return this.values.has(name); }
}

export class FakeElement implements FakeNode {
  nodeType = 1;
  parentElement: FakeElement | null = null;
  childNodes: FakeNode[] = [];
  style: FakeStyle;
  box = { left: 0, top: 0, width: 100, height: 40 };
  constructor(public tagName: string, private attrs: Record<string, string> = {}, inlineStyle: Record<string, string> = {}) {
    this.style = new FakeStyle(inlineStyle);
  }
  get children(): FakeElement[] { return this.childNodes.filter((node): node is FakeElement => node.nodeType === 1); }
  getAttribute(name: string): string | null { return name in this.attrs ? this.attrs[name]! : null; }
  getBoundingClientRect() { return { ...this.box, x: this.box.left, y: this.box.top }; }
  append(...nodes: Array<FakeElement | string>): this {
    for (const node of nodes) {
      const child: FakeNode = typeof node === 'string' ? { nodeType: 3, nodeValue: node, parentElement: this } : node;
      child.parentElement = this;
      this.childNodes.push(child);
    }
    return this;
  }
}

export const el = (tag: string, attrs: Record<string, string> = {}, ...children: Array<FakeElement | string>) =>
  new FakeElement(tag.toUpperCase(), attrs).append(...children);

/** `<html><body>…children</body></html>` and returns body. */
export function page(...children: FakeElement[]): FakeElement {
  const body = el('body', {}, ...children);
  el('html', {}, body);
  return body;
}

/**
 * A Module exporting Ergo's C bridge (`include/ergo/live_review/c_bridge.h`, `ergo_lr_*`) with Ergo's
 * buffer rules: JSON functions return the length without the NUL and write only when length + 1 fits.
 */
export function fakeErgoModule() {
  const HEAPU8 = new Uint8Array(1 << 20);
  let top = 16;
  const malloc = (size: number) => {
    const pointer = top;
    top += Math.ceil(Math.max(size, 1) / 8) * 8;
    if (top > HEAPU8.length) top = 16;
    return pointer;
  };
  const text = (pointer: number) => {
    let end = pointer;
    while (HEAPU8[end] !== 0) end += 1;
    return new TextDecoder().decode(HEAPU8.slice(pointer, end));
  };
  const state = {
    boundaries: [] as unknown[],
    refuseLayout: false,
    capturePolls: [] as number[],
    image: { width: 0, height: 0, rgba: [] as number[] },
    lastJsonLength: 0,
    calls: {
      pauseReason: '', released: [] as number[], boundaryPoint: [] as number[], boundaryCapacities: [] as number[],
      editableId: '', applied: [] as unknown[], reverted: '', inputCapture: -1,
    },
  };
  const writeJson = (value: unknown, buffer: number, capacity: number) => {
    const bytes = new TextEncoder().encode(JSON.stringify(value));
    state.lastJsonLength = bytes.length;
    if (bytes.length + 1 > capacity) {
      if (capacity > 0) HEAPU8[buffer] = 0;
      return bytes.length;
    }
    HEAPU8.set(bytes, buffer);
    HEAPU8[buffer + bytes.length] = 0;
    return bytes.length;
  };
  let paused = false;
  const Module = {
    HEAPU8,
    _malloc: malloc,
    _free: () => {},
    _ergo_lr_pause_acquire: (reason: number) => { state.calls.pauseReason = text(reason); paused = true; return 7; },
    _ergo_lr_pause_release: (token: number) => { state.calls.released.push(token); paused = false; },
    _ergo_lr_is_paused: () => (paused ? 1 : 0),
    _ergo_lr_jump_targets_json: (buffer: number, capacity: number) => writeJson([], buffer, capacity),
    _ergo_lr_jump: () => 0,
    _ergo_lr_boundaries_json: (x: number, y: number, buffer: number, capacity: number) => {
      state.calls.boundaryPoint = [x, y];
      state.calls.boundaryCapacities.push(capacity);
      return writeJson(state.boundaries, buffer, capacity);
    },
    _ergo_lr_scene_json: (buffer: number, capacity: number) => writeJson({ layoutId: '', frameId: '', name: '' }, buffer, capacity),
    _ergo_lr_viewport_json: (buffer: number, capacity: number) => writeJson({ x: 0, y: 0, width: 640, height: 360, scale: 1 }, buffer, capacity),
    _ergo_lr_capture_request: () => 1,
    _ergo_lr_capture_poll: (width: number, height: number) => {
      const code = state.capturePolls.shift() ?? -1;
      if (code === 1) {
        new DataView(HEAPU8.buffer).setInt32(width, state.image.width, true);
        new DataView(HEAPU8.buffer).setInt32(height, state.image.height, true);
      }
      return code;
    },
    _ergo_lr_capture_copy: (buffer: number, capacity: number) => {
      const size = state.image.rgba.length;
      if (size === 0) return -1;
      if (capacity >= size) HEAPU8.set(state.image.rgba, buffer);
      return size;
    },
    _ergo_lr_layout_editable: (id: number) => { state.calls.editableId = text(id); return 1; },
    _ergo_lr_layout_apply: (id: number, x: number, y: number, w: number, h: number, buffer: number, capacity: number) => {
      state.calls.applied = [text(id), x, y, w, h];
      return state.refuseLayout ? -1 : writeJson({ unit: 'design-px', x, y, w, h }, buffer, capacity);
    },
    _ergo_lr_layout_revert: (id: number) => { state.calls.reverted = text(id); },
    _ergo_lr_set_input_capture: (mode: number) => { state.calls.inputCapture = mode; },
  };
  return Object.assign(state, { Module });
}
