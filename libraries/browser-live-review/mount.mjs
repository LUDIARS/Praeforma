/**
 * mountPraeformaLiveReview (design §8.5): builds the closed Shadow DOM UI, wires the tools, the session,
 * the outbox and the sender. Nothing is created before this is called; destroy() removes everything,
 * releases the library's pause requests and reverts trial placements.
 */
import { STYLES } from './ui/styles.mjs';
import { h } from './ui/dom.mjs';
import { isolateEvents } from './ui/isolate.mjs';
import { createToolbar } from './ui/toolbar.mjs';
import { createStage } from './ui/stage.mjs';
import { createNoteEditor } from './ui/note-editor.mjs';
import { loadSettings, saveSettings } from './ui/settings.mjs';
import { createSelectTool } from './tools/select-tool.mjs';
import { createPenTool } from './tools/pen-tool.mjs';
import { createEraserTool } from './tools/eraser-tool.mjs';
import { createLayoutTool } from './tools/layout-tool.mjs';
import { createDomHost } from './dom-host.mjs';
import { createInputCaptureController } from './input-capture.mjs';
import { createPauseControl } from './pause-control.mjs';
import { createReviewSession } from './review-session.mjs';
import { openOutbox } from './outbox.mjs';
import { createSender } from './sender.mjs';
import { postSubmission, submissionEndpoint, validateEndpoint } from './transport.mjs';
import { normalizeApp } from './submission.mjs';
import { CLIENT_LIMITS } from './limits.mjs';

const REJECT_MESSAGES = {
  count: `未送信の提出が上限 (${CLIENT_LIMITS.outboxEntries} 件) に達しています。再送か破棄をしてから提出してください`,
  bytes: '未送信の提出が保管の上限 (64 MiB) に達しています。再送か破棄をしてから提出してください',
};

function outboxSummary(entries, url) {
  const own = entries.filter((entry) => entry.url === url);
  return {
    pending: own.filter((entry) => entry.state === 'pending').length,
    config: own.filter((entry) => entry.state === 'config').length,
    failed: own.filter((entry) => entry.state === 'failed').map((entry) => ({ id: entry.id, reason: entry.reason })),
    total: entries.length,
  };
}

function safe(fn, fallback) {
  try {
    return fn();
  } catch {
    return fallback;
  }
}

export function mountPraeformaLiveReview(options) {
  const pageUrl = globalThis.location?.href;
  const url = submissionEndpoint(options, pageUrl);
  const healthUrl = options.submitUrl ? null : `${validateEndpoint(options.baseUrl, pageUrl).replace(/\/$/, '')}/api/health`;
  const app = normalizeApp(options.app);
  const userHost = options.host ?? {};
  const fetcher = options.fetch ?? globalThis.fetch.bind(globalThis);
  const headers = options.submitUrl ? undefined : options.headers;

  const shadowHost = h('div', { 'data-praeforma-live-review': '' });
  const root = shadowHost.attachShadow({ mode: 'closed' });
  const ownElement = (element) => element === shadowHost || shadowHost.contains(element);
  const host = { ...userHost };
  if (typeof host.boundariesAt !== 'function') host.boundariesAt = createDomHost({ exclude: ownElement }).boundariesAt;

  const settings = loadSettings();
  let layoutId = options.layoutId;
  let redline = false;
  let tool = 'select';
  let busy = null;
  let reach = 'unknown';
  let outbox = { pending: 0, config: 0, failed: [], total: 0 };
  let persistent = true;
  let jumpTargets = [];
  let disposed = false;
  let sender = null;
  let lastNoteFocus = false;
  let discardArmedAt = 0;

  const capture = createInputCaptureController(typeof host.setInputCapture === 'function' ? (mode) => host.setInputCapture(mode) : undefined);
  const pause = createPauseControl(host);

  const viewport = () => {
    const fromHost = safe(() => host.viewport?.(), undefined);
    if (fromHost && fromHost.width > 0 && fromHost.height > 0) return fromHost;
    const target = options.target;
    if (target?.getBoundingClientRect) {
      const box = target.getBoundingClientRect();
      if (box.width > 0 && box.height > 0) return { x: box.left, y: box.top, width: box.width, height: box.height, scale: globalThis.devicePixelRatio || 1 };
    }
    return { x: 0, y: 0, width: globalThis.innerWidth, height: globalThis.innerHeight, scale: globalThis.devicePixelRatio || 1 };
  };
  const scene = () => {
    const fromHost = safe(() => host.scene?.(), undefined);
    if (fromHost && typeof fromHost === 'object') return fromHost;
    return layoutId ? { layoutId } : undefined;
  };

  const senderProxy = {
    admission: (bytes) => sender.admission(bytes),
    submit: (id, bytes) => sender.submit(id, bytes),
  };
  const session = createReviewSession({ host, pause, app, viewport, scene, sender: senderProxy, onChange: () => render() });

  const editor = createNoteEditor({
    onConfirm: (text) => {
      if (editorTarget === 'pending') session.commitPending(text);
      else if (editorTarget) session.updateNote(editorTarget, text);
      editorTarget = null;
      stage.requestDraw();
    },
    onCancel: () => {
      if (editorTarget === 'pending') session.cancelPending();
      editorTarget = null;
      stage.requestDraw();
    },
    onFocusChange: (focused) => noteFocus(focused),
  });
  let editorTarget = null; // 'pending' or an annotation id

  function noteFocus(focused) {
    lastNoteFocus = focused;
    capture.update({ noteFocused: focused });
  }

  /** Commit a pending mark with whatever is typed so far (another action started). */
  function flushPending() {
    if (editor.isOpen) editor.confirm();
    else if (session.pending) session.commitPending('');
  }

  const ctx = {
    boundariesAt: (x, y) => safe(() => host.boundariesAt(x, y), []) ?? [],
    redraw: () => stage.requestDraw(),
    message: (text) => session.setMessage(text),
    pending: () => session.pending,
    startSelect(boundary, rect, point) {
      flushPending();
      if (session.startSelect(boundary, rect)) {
        editorTarget = 'pending';
        editor.show(point.x, point.y);
      }
    },
    updateSelect: (boundary) => session.updateSelect(boundary),
    addPenStroke(points, point) {
      const hadPending = session.pending?.kind === 'pen';
      if (!hadPending) flushPending();
      if (session.addPenStroke(points) && !hadPending) {
        editorTarget = 'pending';
        editor.show(point.x, point.y);
      }
    },
    erase(x, y, radius) {
      const reverted = session.erase(x, y, radius);
      for (const id of reverted) tools.layout.forget(id);
    },
    layoutEditable: (boundary) => session.layoutEditable(boundary),
    layoutCurrentRect: (boundary) => session.layoutCurrentRect(boundary),
    layoutApply: (boundary, rect) => session.layoutApply(boundary, rect),
    layoutCommit(boundary, rect, point) {
      flushPending();
      const result = session.layoutCommit(boundary, rect);
      if (result.action === 'added') {
        editorTarget = result.id;
        editor.show(point.x, point.y);
      }
      if (result.action === 'removed') tools.layout.forget(boundary.target.id);
    },
  };

  const tools = {
    select: createSelectTool(ctx),
    pen: createPenTool(ctx),
    eraser: createEraserTool(ctx),
    layout: createLayoutTool(ctx),
  };
  const stage = createStage({
    tool: () => tools[tool],
    marks: () => ({ annotations: session.draft.annotations, viewport: viewport() }),
  });

  function setRedline(on) {
    if (on === redline) return;
    if (!on) flushPending();
    redline = on;
    if (on) {
      if (settings.autoPause) pause.acquire('redline');
    } else {
      pause.release('redline');
      Object.values(tools).forEach((item) => item.reset());
    }
    capture.update({ redline: on });
    stage.setVisible(on, tool);
    render();
  }

  async function submit() {
    if (busy) return;
    flushPending();
    busy = session.capturing ? 'capturing' : 'sending';
    render();
    let result;
    try {
      result = await session.submit();
    } catch (error) {
      result = { outcome: 'error', reason: error instanceof Error ? error.message : String(error) };
    }
    busy = null;
    if (result.outcome === 'done') {
      const replayed = result.replayed ? ' (再送)' : '';
      const warnings = result.warnings?.length ? ` 警告: ${result.warnings.join(', ')}` : '';
      session.setMessage(`登録しました${replayed}: ${result.task?.id ?? ''}${warnings}`);
    } else if (result.outcome === 'rejected') {
      session.setMessage(REJECT_MESSAGES[result.reason] ?? '提出できませんでした');
    } else if (result.outcome === 'retry' || result.outcome === 'queued') {
      session.setMessage('未送信として保管しました。時間をおいて自動で送り直します');
    } else if (result.outcome === 'config') {
      session.setMessage('認証または権限の設定を確かめてから再送してください');
    } else if (result.outcome === 'empty') {
      session.setMessage('');
    } else {
      session.setMessage(`提出に失敗しました: ${result.reason ?? ''}`);
    }
    stage.requestDraw();
    render();
  }

  const toolbar = createToolbar({
    toggleCollapsed() {
      settings.collapsed = !settings.collapsed;
      saveSettings(settings);
      render();
    },
    togglePause() {
      if (pause.has('user')) pause.release('user');
      else if (!pause.acquire('user')) session.setMessage('このアプリは停止できません');
      render();
    },
    toggleRedline: () => setRedline(!redline),
    async jump(id) {
      const target = jumpTargets.find((item) => item.id === id);
      let ok = false;
      try {
        ok = Boolean(await host.jump?.(id));
      } catch {
        ok = false;
      }
      if (ok && target?.layoutId) layoutId = target.layoutId;
      session.setMessage(ok ? '' : 'ジャンプできませんでした');
    },
    setAutoPause(value) {
      settings.autoPause = value;
      saveSettings(settings);
      render();
    },
    resend: () => sender?.resendAll(),
    discardOutbox: (id) => sender?.discard(id),
    selectTool(name) {
      if (name === 'layout' && !session.layoutAvailable) return;
      flushPending();
      tools[tool].reset();
      tool = name;
      stage.setTool(name);
      stage.focus();
      render();
    },
    submit: () => { void submit(); },
    discard() {
      // EG-LR-6: annotations are dropped only after a confirmation (a second press within 4 s; no modal
      // dialog, which would stop the app's frame loop).
      const now = Date.now();
      if (now - discardArmedAt > 4000) {
        discardArmedAt = now;
        session.setMessage('もう一度「破棄」を押すと、未提出の指摘と試し置きをすべて破棄します');
        return;
      }
      discardArmedAt = 0;
      session.setMessage('');
      if (editor.isOpen) editor.cancel();
      session.discard();
      Object.values(tools).forEach((item) => item.reset());
      stage.requestDraw();
    },
    revertAll() {
      session.revertAll();
      tools.layout.reset();
      stage.requestDraw();
    },
    removeAnnotation(id) {
      const removed = session.remove(id);
      if (removed?.kind === 'layout') tools.layout.forget(removed.target.id);
      stage.requestDraw();
    },
    editNote: (id, text) => session.updateNote(id, text),
    noteFocus,
    overToolbar: (over) => capture.update({ overToolbar: over }),
    moveTo(anchor) {
      settings.anchor = anchor;
      saveSettings(settings);
      render();
    },
  });

  function render() {
    if (disposed) return;
    const currentScene = scene();
    toolbar.render({
      anchor: settings.anchor,
      collapsed: settings.collapsed,
      autoPause: settings.autoPause,
      canPause: pause.canPause,
      userPaused: pause.has('user'),
      paused: pause.paused,
      pausedByOther: pause.pausedByOther,
      redline,
      tool,
      layoutAvailable: session.layoutAvailable,
      inputGate: typeof host.setInputCapture === 'function',
      jumpTargets,
      sceneName: currentScene?.name ?? currentScene?.layoutId ?? '',
      reach,
      outbox,
      persistent,
      annotations: session.draft.annotations,
      busy: busy === 'sending' && session.capturing ? 'capturing' : busy,
      submitBlocked: outbox.total >= CLIENT_LIMITS.outboxEntries ? REJECT_MESSAGES.count : null,
      trialCount: session.trialCount,
      message: session.message,
    });
    stage.requestDraw();
  }

  async function probeHealth() {
    if (!healthUrl) return;
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), CLIENT_LIMITS.requestTimeoutMs);
    try {
      const response = await fetcher(healthUrl, { redirect: 'manual', cache: 'no-store', signal: controller.signal });
      reach = response.ok ? 'ok' : 'error';
    } catch {
      reach = 'error';
    } finally {
      clearTimeout(timer);
    }
    render();
  }

  root.append(h('style', { text: STYLES }), stage.element, toolbar.element, editor.element);
  const unisolate = isolateEvents(shadowHost);
  (options.container ?? document.body).append(shadowHost);
  jumpTargets = safe(() => host.jumpTargets?.() ?? [], []);
  render();

  void (async () => {
    const store = await openOutbox(options.indexedDB);
    if (disposed) {
      store.close();
      return;
    }
    persistent = store.persistent;
    sender = createSender({
      outbox: store,
      url,
      send: (entry) => postSubmission({ url: entry.url, bytes: entry.bytes, headers, fetch: fetcher }),
      onChange: ({ entries, last }) => {
        outbox = outboxSummary(entries, url);
        if (last) reach = last.status === 0 ? 'error' : 'ok';
        render();
      },
    });
    await sender.refresh();
    sender.start();
  })();
  void probeHealth();

  return {
    /** Tell the library the current Pf scene (apps without host.scene). */
    setScene(next) {
      layoutId = next || undefined;
      render();
    },
    /** Reload the jump targets (when the app's list changed). */
    refreshJumpTargets() {
      jumpTargets = safe(() => host.jumpTargets?.() ?? [], []);
      render();
    },
    destroy() {
      if (disposed) return;
      if (lastNoteFocus) noteFocus(false);
      disposed = true;
      session.dispose();
      pause.releaseAll();
      capture.reset();
      sender?.dispose();
      stage.dispose();
      unisolate();
      shadowHost.remove();
    },
  };
}
