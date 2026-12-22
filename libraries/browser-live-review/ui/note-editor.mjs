/**
 * Note field shown next to each selection / pen group (design §6.2). Enter or 確定 confirms (empty is
 * allowed), Shift+Enter adds a line, Escape cancels. IME composition is left to the browser: Enter that
 * ends a composition does not confirm. Focus is reported for input arbitration (§5.4).
 */
import { h } from './dom.mjs';

export function createNoteEditor({ onConfirm, onCancel, onFocusChange }) {
  const field = h('textarea', { maxLength: 2000, placeholder: '注釈 (空でも確定できます)', 'aria-label': '注釈' });
  const confirm = h('button', { type: 'button', className: 'primary', text: '確定', onclick: () => finish(true) });
  const cancel = h('button', { type: 'button', text: '取消', onclick: () => finish(false) });
  const element = h('div', { className: 'editor', hidden: true }, [field, h('div', { className: 'row' }, [cancel, confirm])]);
  let open = false;

  function finish(ok) {
    if (!open) return;
    open = false;
    const text = field.value;
    element.hidden = true;
    field.blur();
    if (ok) onConfirm(text);
    else onCancel();
  }

  field.addEventListener('keydown', (event) => {
    if (event.isComposing || event.keyCode === 229) return;
    if (event.key === 'Enter' && !event.shiftKey) {
      event.preventDefault();
      finish(true);
    } else if (event.key === 'Escape') {
      event.preventDefault();
      finish(false);
    }
  });
  field.addEventListener('focus', () => onFocusChange(true));
  field.addEventListener('blur', () => onFocusChange(false));

  return {
    element,
    get isOpen() { return open; },
    /** Open near client point (x, y) with an initial text. */
    show(x, y, text = '') {
      open = true;
      field.value = text;
      element.hidden = false;
      const width = 270;
      const height = 110;
      element.style.left = `${Math.max(8, Math.min(x + 12, globalThis.innerWidth - width - 8))}px`;
      element.style.top = `${Math.max(8, Math.min(y + 12, globalThis.innerHeight - height - 8))}px`;
      queueMicrotask(() => field.focus());
    },
    /** Current text (used when the pending mark is committed by another action). */
    get value() { return field.value; },
    confirm: () => finish(true),
    cancel: () => finish(false),
  };
}
