/**
 * Numbered list of confirmed annotations (design §6.2): edit the note, delete one (a layout annotation is
 * reverted with 元に戻す, §17.2). Rows are reused by id so a note being typed keeps its focus.
 */
import { h } from './dom.mjs';

const KIND_LABELS = { select: '選択', pen: '赤ペン', layout: '配置' };

/** Short label of an annotation: kind and target. */
export function annotationLabel(annotation) {
  const kind = KIND_LABELS[annotation.kind] ?? annotation.kind;
  const name = annotation.target?.label || annotation.target?.path || annotation.target?.id;
  return name ? `${kind}: ${name}` : kind;
}

export function createAnnotationList(actions) {
  const element = h('ol', { className: 'list' });
  const rows = new Map();

  function rowFor(annotation) {
    const existing = rows.get(annotation.id);
    if (existing) return existing;
    const label = h('div', { className: 'label' });
    const note = h('textarea', { rows: 2, maxLength: 2000, placeholder: '注釈' });
    note.addEventListener('input', () => actions.editNote(annotation.id, note.value));
    note.addEventListener('focus', () => actions.noteFocus(true));
    note.addEventListener('blur', () => actions.noteFocus(false));
    const remove = h('button', { type: 'button', onclick: () => actions.removeAnnotation(annotation.id) });
    const row = { element: h('li', {}, [label, note, h('div', { className: 'row' }, [remove])]), label, note, remove };
    rows.set(annotation.id, row);
    return row;
  }

  return {
    element,
    render(annotations) {
      const ids = new Set(annotations.map((item) => item.id));
      for (const [id, row] of rows) {
        if (!ids.has(id)) {
          row.element.remove();
          rows.delete(id);
        }
      }
      annotations.forEach((annotation, index) => {
        const row = rowFor(annotation);
        row.label.textContent = `${index + 1}. ${annotationLabel(annotation)}`;
        if (row.note.ownerDocument?.activeElement !== row.note && row.note.getRootNode?.().activeElement !== row.note) row.note.value = annotation.note ?? '';
        row.remove.textContent = annotation.kind === 'layout' ? '元に戻す' : '削除';
        if (element.children[index] !== row.element) element.insertBefore(row.element, element.children[index] ?? null);
      });
    },
  };
}
