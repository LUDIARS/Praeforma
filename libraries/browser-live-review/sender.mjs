/**
 * Send queue over the outbox (design §5.3 EG-LR-3): write first, then send; resend the same bytes;
 * back off 5 s → 1 h for `retry`; keep `failed` and `config` without resending; one pass at start.
 * Only entries addressed to the current destination are sent (a changed project keeps old entries).
 */
import { checkOutboxAdmission } from './outbox.mjs';
import { retryDelayMs } from './transport.mjs';

/**
 * @param {object} options
 * @param {object} options.outbox      from openOutbox()
 * @param {string} options.url         current destination
 * @param {(entry) => Promise<object>} options.send   one POST (postSubmission)
 * @param {(event) => void} options.onChange          called with { entries, last } after every change
 */
export function createSender({ outbox, url, send, onChange, now = () => Date.now(), timers = globalThis }) {
  let timer = null;
  let running = false;
  let disposed = false;
  let last = null;

  async function notify() {
    if (disposed) return;
    onChange?.({ entries: await outbox.list(), last });
  }

  function schedule(entries) {
    if (timer !== null) timers.clearTimeout(timer);
    timer = null;
    const waiting = entries.filter((entry) => entry.state === 'pending' && entry.url === url);
    if (disposed || waiting.length === 0) return;
    const next = Math.min(...waiting.map((entry) => entry.nextAt));
    timer = timers.setTimeout(() => { timer = null; void pump(); }, Math.max(0, next - now()));
  }

  async function attempt(entry) {
    const result = await send(entry);
    last = { status: result.status, outcome: result.outcome, at: now(), id: entry.id, task: result.task, warnings: result.warnings, reason: result.reason };
    if (result.outcome === 'done') {
      await outbox.remove(entry.id);
    } else if (result.outcome === 'retry') {
      await outbox.put({ ...entry, attempts: entry.attempts + 1, nextAt: now() + retryDelayMs(entry.attempts), reason: result.reason ?? '' });
    } else {
      await outbox.put({ ...entry, state: result.outcome, reason: result.reason ?? '' });
    }
    return result;
  }

  async function pump() {
    if (running || disposed) return;
    running = true;
    try {
      for (;;) {
        const due = (await outbox.list()).find((entry) => entry.state === 'pending' && entry.url === url && entry.nextAt <= now());
        if (!due || disposed) break;
        await attempt(due);
      }
    } finally {
      running = false;
      const entries = await outbox.list();
      schedule(entries);
      await notify();
    }
  }

  return {
    /** Admission check for a body of `byteLength` bytes. */
    async admission(byteLength) {
      return checkOutboxAdmission(await outbox.list(), byteLength);
    },
    /** Store then send. Returns the send result of this submission (`queued` when another send is running). */
    async submit(id, bytes) {
      const check = checkOutboxAdmission(await outbox.list(), bytes.byteLength);
      if (!check.ok) return { outcome: 'rejected', reason: check.reason };
      const entry = { id, url, bytes, createdAt: new Date(now()).toISOString(), state: 'pending', attempts: 0, nextAt: now(), reason: '' };
      await outbox.put(entry);
      if (running) {
        await notify();
        return { outcome: 'queued' };
      }
      running = true;
      let result;
      try {
        result = await attempt(entry);
      } finally {
        running = false;
      }
      schedule(await outbox.list());
      await notify();
      return result;
    },
    /** Manual resend: `pending` and `config` entries for this destination are sent now. */
    async resendAll() {
      for (const entry of await outbox.list()) {
        if (entry.url === url && (entry.state === 'pending' || entry.state === 'config')) await outbox.put({ ...entry, state: 'pending', nextAt: now() });
      }
      await pump();
    },
    /** Drop one entry (the discard button of a failed submission). */
    async discard(id) {
      await outbox.remove(id);
      schedule(await outbox.list());
      await notify();
    },
    /** Startup pass (EG-LR-3: send once at start). */
    start() { void pump(); },
    refresh: notify,
    dispose() {
      disposed = true;
      if (timer !== null) timers.clearTimeout(timer);
      timer = null;
    },
  };
}
