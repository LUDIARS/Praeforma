/**
 * Trial placement for DOM elements (design §8.5, §17.2): moving appends `translate()` after the element's
 * existing transform (never replacing it), resizing sets inline `width` / `height`, and `revert` puts
 * the original inline values back. Only the page in memory changes (EG-LR-9).
 * Elements whose layout affects siblings (flex / grid children) may not look like the final fix.
 */

const PROPERTIES = ['transform', 'width', 'height'];

/** Existing transform + `translate(dx px, dy px)` appended at the end. `none` counts as empty. */
export function composeTransform(original, dx, dy) {
  const base = !original || original === 'none' ? '' : String(original).trim();
  const move = `translate(${round(dx)}px, ${round(dy)}px)`;
  return base ? `${base} ${move}` : move;
}

const round = (value) => Math.round(value * 100) / 100;

function readInline(style) {
  return Object.fromEntries(PROPERTIES.map((name) => [name, { value: style.getPropertyValue(name), priority: style.getPropertyPriority(name) }]));
}

function writeOne(style, name, { value, priority }) {
  if (value) style.setProperty(name, value, priority);
  else style.removeProperty(name);
}

function writeInline(style, saved) {
  for (const name of PROPERTIES) writeOne(style, name, saved[name]);
}

/**
 * @param {object} [options]
 * @param {(target, boundary) => Element | null} [options.resolve]  element of a boundary (default: boundary.element)
 * @param {(element: Element) => CSSStyleDeclaration} [options.getComputedStyle]
 */
export function createDomLayoutHost(options = {}) {
  const computed = options.getComputedStyle ?? ((element) => globalThis.getComputedStyle(element));
  const resolve = options.resolve ?? ((boundary) => boundary?.element ?? null);
  /** target id → { element, saved inline values, base transform, first box, computed size } */
  const records = new Map();

  function recordFor(boundary) {
    const id = boundary.target?.id;
    if (!id) return null;
    const existing = records.get(id);
    if (existing) return existing;
    const element = resolve(boundary);
    if (!element?.style) return null;
    const style = computed(element);
    const box = element.getBoundingClientRect();
    const record = {
      element,
      saved: readInline(element.style),
      baseTransform: element.style.getPropertyValue('transform') || style.transform || '',
      box: { x: box.left, y: box.top, width: box.width, height: box.height },
      width: parseFloat(style.width) || box.width,
      height: parseFloat(style.height) || box.height,
    };
    records.set(id, record);
    return record;
  }

  return {
    editable(boundary) {
      const element = resolve(boundary);
      return Boolean(boundary?.target?.id && element?.style && typeof element.getBoundingClientRect === 'function');
    },
    /** Move / resize to client rect `rect`; returns `{ unit: 'css-px', rect: [x, y, w, h] }` or null. */
    apply(boundary, rect) {
      const record = recordFor(boundary);
      if (!record || !(rect.width > 0) || !(rect.height > 0)) return null;
      const { element, box } = record;
      const width = record.width * (rect.width / box.width);
      const height = record.height * (rect.height / box.height);
      element.style.setProperty('transform', composeTransform(record.baseTransform, rect.x - box.x, rect.y - box.y));
      // An unchanged size keeps (or gets back) the original inline value.
      for (const [name, changed, value] of [['width', rect.width !== box.width, width], ['height', rect.height !== box.height, height]]) {
        if (changed) element.style.setProperty(name, `${round(value)}px`);
        else writeOne(element.style, name, record.saved[name]);
      }
      return { unit: 'css-px', rect: [round(rect.x), round(rect.y), round(rect.width), round(rect.height)] };
    },
    revert(boundary) {
      const id = typeof boundary === 'string' ? boundary : boundary?.target?.id;
      const record = id ? records.get(id) : undefined;
      if (!record) return;
      writeInline(record.element.style, record.saved);
      records.delete(id);
    },
  };
}
