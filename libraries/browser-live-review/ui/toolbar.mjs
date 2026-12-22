/**
 * Toolbar (design §6.1) and the redline panel (§6.2): play / pause, 修正, jump, status, settings; in the
 * redline mode the tools, the numbered list, 修正を提出 (only with ≥ 1 annotation, EG-LR-2), 破棄 and 終了.
 */
import { h, replaceChildren } from './dom.mjs';
import { createAnnotationList } from './annotation-list.mjs';
import { snapAnchor } from './settings.mjs';

const TOOL_LABELS = { select: '選択', pen: '赤ペン', layout: '配置', eraser: '消しゴム' };
const REACH = { unknown: ['Pf: 未確認', ''], ok: ['Pf: 到達', 'ok'], error: ['Pf: 失敗', 'bad'] };

export function createToolbar(actions) {
  const title = h('span', { className: 'title', text: 'ライブレビュー' });
  const collapse = h('button', { type: 'button', title: '折りたたむ', text: '–', onclick: () => actions.toggleCollapsed() });
  const head = h('div', { className: 'head' }, [title, collapse]);
  const pause = h('button', { type: 'button', onclick: () => actions.togglePause() });
  const redline = h('button', { type: 'button', onclick: () => actions.toggleRedline() });
  const jump = h('select', { title: 'ジャンプ', onchange: () => { if (jump.value) actions.jump(jump.value); jump.value = ''; } });
  const autoPause = h('input', { type: 'checkbox', onchange: () => actions.setAutoPause(autoPause.checked) });
  const status = h('div', { className: 'status' });
  const outbox = h('ul', { className: 'outbox' });
  const tools = h('div', { className: 'row' });
  const list = createAnnotationList(actions);
  const submitRow = h('div', { className: 'row' });
  const notes = h('div', { className: 'note-line' });
  const message = h('div', { className: 'message' });
  const trial = h('div', { className: 'row' });
  const redlinePanel = h('div', {}, [tools, list.element, submitRow, notes]);
  const body = h('div', { className: 'body' }, [
    h('div', { className: 'row' }, [pause, redline, jump]),
    h('label', { className: 'row' }, [autoPause, '修正で自動停止']),
    status, outbox, trial, redlinePanel, message,
  ]);
  const element = h('div', { className: 'bar', role: 'toolbar', 'aria-label': 'Praeforma ライブレビュー' }, [head, body]);

  element.addEventListener('pointerenter', () => actions.overToolbar(true));
  element.addEventListener('pointerleave', () => actions.overToolbar(false));
  head.addEventListener('pointerdown', (event) => {
    if (event.target === collapse) return;
    head.setPointerCapture?.(event.pointerId);
    const finish = (up) => {
      head.removeEventListener('pointerup', finish);
      actions.moveTo(snapAnchor(up.clientX, up.clientY, globalThis.innerWidth, globalThis.innerHeight));
    };
    head.addEventListener('pointerup', finish);
  });

  function renderTools(view) {
    replaceChildren(tools, Object.entries(TOOL_LABELS).map(([tool, label]) => {
      const disabled = tool === 'layout' && !view.layoutAvailable;
      return h('button', {
        type: 'button', text: label, 'aria-pressed': String(view.tool === tool), disabled,
        title: disabled ? 'アプリが配置の書き換えに対応していません' : undefined,
        onclick: () => actions.selectTool(tool),
      });
    }));
  }

  function renderSubmit(view) {
    const children = [];
    if (view.annotations.length > 0) {
      const label = view.busy === 'capturing' ? '撮影中…' : view.busy === 'sending' ? '送信中…' : `修正を提出 (${view.annotations.length})`;
      children.push(h('button', { type: 'button', className: 'primary', text: label, disabled: Boolean(view.busy || view.submitBlocked), title: view.submitBlocked ?? undefined, onclick: () => actions.submit() }));
      children.push(h('button', { type: 'button', className: 'danger', text: '破棄', disabled: Boolean(view.busy), onclick: () => actions.discard() }));
    }
    children.push(h('button', { type: 'button', text: '終了', onclick: () => actions.toggleRedline() }));
    replaceChildren(submitRow, children);
    const lines = ['赤入れの画像にはアプリの画面がそのまま写り、Pf に保存されます。'];
    if (!view.inputGate) lines.push('このアプリは機器の入力を止められません (ゲームパッドや window で受けるキーはゲームに届きます)。');
    if (!view.persistent) lines.push('この環境では未送信の提出を保管できません。送信に失敗した提出はページを閉じると失われます。');
    if (view.submitBlocked) lines.push(view.submitBlocked);
    replaceChildren(notes, lines.map((line) => h('div', { text: line })));
  }

  function renderStatus(view) {
    const [reachText, reachClass] = REACH[view.reach] ?? REACH.unknown;
    const pauseText = view.paused ? (view.pausedByOther ? '停止中 (他の要求)' : '停止中') : '再生中';
    replaceChildren(status, [
      h('div', { text: pauseText, className: view.paused ? 'bad' : undefined }),
      h('div', { text: reachText, className: reachClass || undefined }),
      view.sceneName ? h('div', { text: `シーン: ${view.sceneName}` }) : null,
      h('div', {}, [`未送信: ${view.outbox.pending + view.outbox.config} 件 `,
        view.outbox.pending + view.outbox.config > 0 ? h('button', { type: 'button', text: '再送', onclick: () => actions.resend() }) : null]),
    ]);
    replaceChildren(outbox, view.outbox.failed.map((item) => h('li', {}, [
      h('span', { text: `失敗: ${item.reason || '不明'}` }),
      h('button', { type: 'button', text: '破棄', onclick: () => actions.discardOutbox(item.id) }),
    ])));
  }

  function renderJump(view) {
    jump.disabled = view.jumpTargets.length === 0;
    jump.title = view.jumpTargets.length === 0 ? 'ジャンプ先がありません' : 'ジャンプ';
    replaceChildren(jump, [h('option', { value: '', text: 'ジャンプ…' }), ...view.jumpTargets.map((item) => h('option', { value: item.id, text: item.label || item.id }))]);
  }

  return {
    element,
    render(view) {
      element.dataset.anchor = view.anchor;
      element.classList.toggle('collapsed', view.collapsed);
      collapse.textContent = view.collapsed ? '+' : '–';
      pause.textContent = view.userPaused ? '再生' : '停止';
      pause.disabled = !view.canPause;
      pause.title = view.canPause ? '' : 'このアプリは停止できません';
      redline.textContent = view.redline ? '修正を終える' : '修正';
      redline.setAttribute('aria-pressed', String(view.redline));
      autoPause.checked = view.autoPause;
      renderJump(view);
      renderStatus(view);
      replaceChildren(trial, view.trialCount > 0 ? [
        h('span', { text: `試し置き ${view.trialCount} 件` }),
        h('button', { type: 'button', text: '全部元に戻す', onclick: () => actions.revertAll() }),
      ] : []);
      redlinePanel.hidden = !view.redline;
      if (view.redline) {
        renderTools(view);
        list.render(view.annotations);
        renderSubmit(view);
      }
      message.textContent = view.message ?? '';
    },
  };
}
