// @spec live-review §1 DOM の target.attrs
import type { describeDomTarget } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

const ALLOWED = new Set(['selector', 'tag', 'elementId', 'classes', 'role', 'text', 'pfId', 'testId']);

/** C-32: kind dom, only the listed attrs, attrs ≤ 2 KiB, text ≤ 80 chars, classes ≤ 8, id / path / label ≤ 512 chars. */
export default {
  post: (target) => {
    if (target.kind !== 'dom') return 'kind is not dom';
    const keys = Object.keys(target.attrs);
    if (!keys.every((key) => ALLOWED.has(key))) return `unexpected attr ${keys.find((key) => !ALLOWED.has(key))}`;
    if (new TextEncoder().encode(JSON.stringify(target.attrs)).length > 2048) return 'attrs above 2 KiB';
    const text = target.attrs.text;
    if (text !== undefined && (typeof text !== 'string' || [...text].length > 80)) return 'text above 80 chars';
    const classes = target.attrs.classes;
    if (classes !== undefined && (!Array.isArray(classes) || classes.length > 8)) return 'more than 8 classes';
    return [target.id, target.path, target.label].every((value) => [...value].length <= 512) ? true : 'id / path / label above 512 chars';
  },
} satisfies ContractOf<typeof describeDomTarget>;
