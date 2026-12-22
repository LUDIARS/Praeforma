/**
 * Host adapter for an Ergo app built with Emscripten (design §5.4, §8.5, §17.2). It calls Ergo's C bridge
 * `include/ergo/live_review/c_bridge.h` (`ergo_lr_*`, names in `ergo-bridge.mjs`); the UI and the sending
 * stay in this library.
 *
 * Every feature is offered only when its functions are exported by the Module; a Module without the bridge
 * yields a host with no features.
 * Rects from the bridge are CSS px with the canvas top-left as origin; this adapter turns them into
 * client coordinates. JSON is written into a caller buffer; the bridge returns the length without the NUL
 * and, when length + 1 does not fit, the call is repeated with length + 1 bytes (the bridge never hands
 * out memory to free).
 * Link settings the app needs: `_malloc`, `_free` (EXPORTED_FUNCTIONS) and `HEAPU8` (EXPORTED_RUNTIME_METHODS).
 */
import { ERGO_BRIDGE, INPUT_CAPTURE_CODES, bridgeJsonStep, captureStep, layoutResultFromBridge } from './ergo-bridge.mjs';

/** Feature → whether every function it needs is exported (and the memory helpers exist). */
export function bridgeFeatures(Module) {
  const has = (...names) => names.every((name) => typeof Module?.[ERGO_BRIDGE[name]] === 'function');
  const memory = typeof Module?._malloc === 'function' && typeof Module?._free === 'function' && Boolean(Module?.HEAPU8);
  return {
    pause: has('acquirePause', 'releasePause'),
    isPaused: has('isPaused'),
    jump: memory && has('jumpTargets', 'jump'),
    boundaries: memory && has('boundariesAt'),
    scene: memory && has('scene'),
    viewport: memory && has('viewport'),
    capture: memory && has('requestCapture', 'captureSize', 'captureCopy'),
    layout: memory && has('layoutEditable', 'layoutApply', 'layoutRevert'),
    inputCapture: has('setInputCapture'),
  };
}

function memoryOf(Module) {
  const heap = () => Module.HEAPU8;
  function withBytes(bytes, use) {
    const pointer = Module._malloc(bytes.length + 1);
    try {
      heap().set(bytes, pointer);
      heap()[pointer + bytes.length] = 0;
      return use(pointer);
    } finally {
      Module._free(pointer);
    }
  }
  const withString = (text, use) => withBytes(new TextEncoder().encode(text), use);
  /** Call `fill(pointer, cap)` that returns the JSON length without the NUL; grow once to length + 1. */
  function readJson(fill) {
    let cap = 4096;
    for (let round = 0; round < 2; round += 1) {
      const pointer = Module._malloc(cap);
      try {
        const step = bridgeJsonStep(fill(pointer, cap), cap);
        if (step.action === 'none') return null;
        if (step.action === 'read') {
          // HEAPU8 may be a SharedArrayBuffer (-pthread): copy before decoding.
          const text = new TextDecoder().decode(heap().slice(pointer, pointer + step.length));
          try {
            return JSON.parse(text);
          } catch {
            return null;
          }
        }
        cap = step.capacity;
      } finally {
        Module._free(pointer);
      }
    }
    return null;
  }
  return { heap, withString, readJson };
}

/**
 * @param {object} Module  the Emscripten module
 * @param {{ canvas: HTMLCanvasElement, requestFrame?: (callback) => void }} options
 */
export function createErgoWasmHost(Module, { canvas, requestFrame = (callback) => globalThis.requestAnimationFrame(callback) } = {}) {
  const features = bridgeFeatures(Module);
  const call = (name, ...args) => Module[ERGO_BRIDGE[name]](...args);
  const memory = memoryOf(Module);
  const hasMemory = typeof Module?._malloc === 'function' && typeof Module?._free === 'function' && Boolean(Module?.HEAPU8);
  const origin = () => {
    const box = canvas.getBoundingClientRect();
    return { x: box.left, y: box.top };
  };
  const toClient = (rect) => {
    const { x, y } = origin();
    return { x: rect[0] + x, y: rect[1] + y, width: rect[2], height: rect[3] };
  };
  const host = { features };
  let token = 0;

  if (features.pause) {
    host.pause = () => {
      if (token !== 0) return true;
      // The reason is diagnostic only; without the memory helpers a null pointer is passed.
      token = Number(hasMemory ? memory.withString('live_review', (pointer) => call('acquirePause', pointer)) : call('acquirePause', 0)) >>> 0;
      return token !== 0;
    };
    host.resume = () => {
      if (token === 0) return;
      call('releasePause', token);
      token = 0;
    };
  }
  if (features.isPaused) host.isPaused = () => call('isPaused') !== 0;
  if (features.jump) {
    host.jumpTargets = () => {
      const list = memory.readJson((pointer, cap) => call('jumpTargets', pointer, cap));
      return Array.isArray(list) ? list.filter((item) => item && typeof item.id === 'string') : [];
    };
    host.jump = (id) => memory.withString(id, (pointer) => call('jump', pointer) !== 0);
  }
  if (features.boundaries) {
    host.boundariesAt = (x, y) => {
      const at = origin();
      const list = memory.readJson((pointer, cap) => call('boundariesAt', x - at.x, y - at.y, pointer, cap));
      if (!Array.isArray(list)) return [];
      return list.filter((item) => Array.isArray(item?.rect) && item.rect.length === 4).map((item) => ({
        rect: toClient(item.rect),
        target: {
          kind: ['ui', 'actor', 'object'].includes(item.kind) ? item.kind : 'object',
          ...(item.id ? { id: String(item.id) } : {}),
          ...(item.path ? { path: String(item.path) } : {}),
          ...(item.label ? { label: String(item.label) } : {}),
          ...(item.attrs && typeof item.attrs === 'object' ? { attrs: item.attrs } : {}),
        },
        bridge: item,
      }));
    };
  }
  if (features.scene) {
    host.scene = () => {
      const scene = memory.readJson((pointer, cap) => call('scene', pointer, cap));
      if (!scene || typeof scene !== 'object') return undefined;
      const result = {};
      for (const key of ['layoutId', 'frameId', 'name']) if (typeof scene[key] === 'string' && scene[key]) result[key] = scene[key];
      return result;
    };
  }
  if (features.viewport) {
    host.viewport = () => {
      const value = memory.readJson((pointer, cap) => call('viewport', pointer, cap));
      if (!value || !(value.width > 0) || !(value.height > 0)) return undefined;
      const at = origin();
      return { x: (value.x ?? 0) + at.x, y: (value.y ?? 0) + at.y, width: value.width, height: value.height, scale: value.scale > 0 ? value.scale : 1 };
    };
  }
  if (features.capture) {
    host.capture = () => new Promise((resolve) => {
      if (call('requestCapture') !== 1) {
        resolve(null);
        return;
      }
      const poll = () => {
        const size = Module._malloc(8);
        try {
          const code = call('captureSize', size, size + 4);
          const view = new DataView(memory.heap().buffer, size, 8);
          const width = view.getInt32(0, true);
          const height = view.getInt32(4, true);
          const step = captureStep(code, width, height);
          if (step === 'pending') {
            requestFrame(poll);
            return;
          }
          if (step === 'failed') {
            resolve(null);
            return;
          }
          const length = width * height * 4;
          const pixels = Module._malloc(length);
          try {
            if (call('captureCopy', pixels, length) !== length) {
              resolve(null);
              return;
            }
            const copy = new Uint8ClampedArray(memory.heap().slice(pixels, pixels + length));
            const target = document.createElement('canvas');
            target.width = width;
            target.height = height;
            target.getContext('2d').putImageData(new ImageData(copy, width, height), 0, 0);
            resolve(target);
          } finally {
            Module._free(pixels);
          }
        } finally {
          Module._free(size);
        }
      };
      requestFrame(poll);
    });
  }
  if (features.layout) {
    const targetId = (boundary) => (typeof boundary === 'string' ? boundary : boundary?.target?.id);
    host.layout = {
      editable: (boundary) => {
        const id = targetId(boundary);
        return Boolean(id) && memory.withString(id, (pointer) => call('layoutEditable', pointer) !== 0);
      },
      apply: (boundary, rect) => {
        const id = targetId(boundary);
        if (!id) return null;
        const at = origin();
        const result = memory.withString(id, (idPointer) => memory.readJson((pointer, cap) => call('layoutApply', idPointer, rect.x - at.x, rect.y - at.y, rect.width, rect.height, pointer, cap)));
        return layoutResultFromBridge(result);
      },
      revert: (boundary) => {
        const id = targetId(boundary);
        if (id) memory.withString(id, (pointer) => call('layoutRevert', pointer));
      },
    };
  }
  if (features.inputCapture) host.setInputCapture = (mode) => call('setInputCapture', INPUT_CAPTURE_CODES[mode] ?? 0);
  return host;
}
