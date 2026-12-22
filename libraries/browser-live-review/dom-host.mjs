/**
 * DOM boundaries (design §8.5): `document.elementsFromPoint` from the innermost element outwards,
 * without the library's own elements, `html` and `body`.
 */
import { describeDomTarget } from './selector.mjs';

/**
 * @param {object} [options]
 * @param {Document} [options.document]
 * @param {(element: Element) => boolean} [options.exclude]  true for elements that are not boundaries
 */
export function createDomHost(options = {}) {
  const doc = options.document ?? globalThis.document;
  return {
    /** Boundaries under client point (x, y), inner → outer: `{ rect, target, element }`. */
    boundariesAt(x, y) {
      const elements = doc.elementsFromPoint(x, y);
      const result = [];
      for (const element of elements) {
        const tag = element.tagName.toLowerCase();
        if (tag === 'html' || tag === 'body') continue;
        if (options.exclude?.(element)) continue;
        const box = element.getBoundingClientRect();
        if (!(box.width > 0) || !(box.height > 0)) continue;
        result.push({ rect: { x: box.left, y: box.top, width: box.width, height: box.height }, target: describeDomTarget(element), element });
      }
      return result;
    },
  };
}
