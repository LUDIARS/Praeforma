/**
 * DOM targets (design §7 "DOM の target.attrs"): a stable CSS path and the attributes
 * `selector` / `tag` / `elementId` / `classes` (≤ 8) / `role` / `text` (≤ 80) / `pfId` / `testId`.
 * Input values are never read; `text` is not taken from input / textarea / select / [contenteditable] /
 * [type=password] or their descendants. Only DOM-like reads (tagName, getAttribute, parentElement,
 * children, childNodes) are used, so the functions run on any element-shaped object.
 */
import { CLIENT_LIMITS, LIMITS } from './limits.mjs';

const ELEMENT_NODE = 1;
const TEXT_NODE = 3;
const SENSITIVE_TAGS = new Set(['input', 'textarea', 'select']);
const STABLE_ID = /^[A-Za-z][A-Za-z0-9_-]*$/;
/** ids with a long digit run or a hash-like tail are usually generated per render. */
const GENERATED_ID = /\d{4,}|[0-9a-f]{8,}$|^:r/i;

const tagOf = (element) => String(element.tagName ?? '').toLowerCase();
const attr = (element, name) => (typeof element.getAttribute === 'function' ? element.getAttribute(name) : null);

/** True for elements whose text must not be collected (inputs and editable regions). */
export function isSensitiveElement(element) {
  const tag = tagOf(element);
  if (SENSITIVE_TAGS.has(tag)) return true;
  if ((attr(element, 'type') ?? '').toLowerCase() === 'password') return true;
  const editable = attr(element, 'contenteditable');
  return editable !== null && editable.toLowerCase() !== 'false';
}

/** True when the element or one of its ancestors is sensitive. */
export function insideSensitive(element) {
  for (let node = element; node; node = node.parentElement) {
    if (node.nodeType === ELEMENT_NODE && isSensitiveElement(node)) return true;
  }
  return false;
}

/** Collapse whitespace and clip to `max` characters (code points). */
export function clipText(value, max) {
  const chars = [...String(value).replace(/\s+/g, ' ').trim()];
  return chars.length > max ? chars.slice(0, max).join('') : chars.join('');
}

/** Visible text of the element, skipping sensitive subtrees, clipped to `max` characters. */
export function visibleText(element, max = CLIENT_LIMITS.domTextChars) {
  if (insideSensitive(element)) return '';
  let text = '';
  const stack = [element];
  while (stack.length > 0 && text.length < max * 4) {
    const node = stack.pop();
    if (node.nodeType === TEXT_NODE) {
      text += `${node.nodeValue ?? ''} `;
      continue;
    }
    if (node.nodeType !== ELEMENT_NODE || (node !== element && isSensitiveElement(node))) continue;
    const tag = tagOf(node);
    if (tag === 'script' || tag === 'style' || tag === 'template') continue;
    const children = Array.from(node.childNodes ?? []);
    for (let index = children.length - 1; index >= 0; index -= 1) stack.push(children[index]);
  }
  return clipText(text, max);
}

function escapeIdent(value) {
  if (globalThis.CSS && typeof globalThis.CSS.escape === 'function') return globalThis.CSS.escape(value);
  return String(value).replace(/[^A-Za-z0-9_-]/g, (char) => `\\${char}`);
}

const escapeAttrValue = (value) => String(value).replace(/["\\]/g, (char) => `\\${char}`);

/** A selector that identifies this element alone, when one is available without position. */
function anchorSelector(element) {
  const pfId = attr(element, 'data-pf-id');
  if (pfId) return `[data-pf-id="${escapeAttrValue(pfId)}"]`;
  const testId = attr(element, 'data-testid');
  if (testId) return `[data-testid="${escapeAttrValue(testId)}"]`;
  const id = attr(element, 'id');
  if (id && STABLE_ID.test(id) && !GENERATED_ID.test(id)) return `#${escapeIdent(id)}`;
  return null;
}

function positionSelector(element) {
  const tag = tagOf(element);
  const parent = element.parentElement;
  if (!parent) return tag;
  const siblings = Array.from(parent.children ?? []).filter((child) => tagOf(child) === tag);
  if (siblings.length <= 1) return tag;
  return `${tag}:nth-of-type(${siblings.indexOf(element) + 1})`;
}

/**
 * Stable CSS path from the nearest anchored ancestor (data-pf-id, data-testid or a stable id) or from
 * `html`, using `:nth-of-type` only where siblings share a tag.
 */
export function cssPath(element) {
  const parts = [];
  for (let node = element; node && node.nodeType === ELEMENT_NODE; node = node.parentElement) {
    const anchor = anchorSelector(node);
    if (anchor) {
      parts.unshift(anchor);
      break;
    }
    parts.unshift(positionSelector(node));
    if (tagOf(node) === 'html') break;
  }
  return parts.join(' > ');
}

const byteLength = (value) => new TextEncoder().encode(JSON.stringify(value)).length;

/** Drop optional attrs (classes, then text, then role) until the JSON fits the 2 KiB limit. */
function fitAttrs(attrs) {
  const result = { ...attrs };
  for (const key of ['classes', 'text', 'role', 'elementId', 'testId', 'pfId']) {
    if (byteLength(result) <= LIMITS.targetAttrsBytes) break;
    delete result[key];
  }
  if (byteLength(result) > LIMITS.targetAttrsBytes) result.selector = clipText(result.selector, 256);
  return result;
}

/** `target` of a DOM boundary (§7): kind `dom`, id (pfId → testId → elementId → selector), path, label, attrs. */
export function describeDomTarget(element) {
  const selector = clipText(cssPath(element), LIMITS.targetTextChars);
  const tag = tagOf(element);
  const elementId = attr(element, 'id') || undefined;
  const pfId = attr(element, 'data-pf-id') || undefined;
  const testId = attr(element, 'data-testid') || undefined;
  const role = attr(element, 'role') || undefined;
  const classes = String(attr(element, 'class') ?? '').split(/\s+/).filter(Boolean).slice(0, CLIENT_LIMITS.domClasses);
  const text = visibleText(element) || undefined;
  const attrs = fitAttrs(Object.fromEntries(Object.entries({
    selector, tag, elementId, classes: classes.length > 0 ? classes : undefined, role, text, pfId, testId,
  }).filter(([, value]) => value !== undefined)));
  const label = attr(element, 'aria-label') ?? (insideSensitive(element) ? '' : text) ?? '';
  const id = pfId ?? testId ?? elementId ?? selector;
  return {
    kind: 'dom',
    id: clipText(id, LIMITS.targetTextChars),
    path: selector,
    label: clipText(label || tag, LIMITS.targetTextChars),
    attrs,
  };
}
