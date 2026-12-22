/**
 * Sending (design §5.3 EG-LR-3, §8.5, §11): the destination check, one POST with a 10 s timeout and no
 * redirects, the result classification, and the retry interval. The response is read up to 64 KiB and only
 * `{ task: { id, title }, replayed, warnings }` and the status code are used.
 */
import { CLIENT_LIMITS } from './limits.mjs';

const LOOPBACK = /^(localhost|127(?:\.\d{1,3}){3}|\[::1\])$/i;

/**
 * Resolve and check a destination URL: `https:`, or `http:` only on loopback; no credentials, query or
 * fragment. Relative URLs (a same-origin relay such as `/api/review/revision-tasks`) resolve against `base`.
 * Returns the URL string or throws.
 */
export function validateEndpoint(url, base) {
  let parsed;
  try {
    parsed = base === undefined ? new URL(url) : new URL(url, base);
  } catch {
    throw new Error('Praeforma live review: invalid URL');
  }
  if (parsed.username || parsed.password || parsed.search || parsed.hash) {
    throw new Error('Praeforma live review: the URL must not carry credentials, a query or a fragment');
  }
  const loopback = LOOPBACK.test(parsed.hostname);
  if (!(parsed.protocol === 'https:' || (parsed.protocol === 'http:' && loopback))) {
    throw new Error('Praeforma live review: use https, or http only on loopback');
  }
  return parsed.href;
}

/** Destination of the POST: `submitUrl`, or `<baseUrl>/api/projects/<projectId>/revision-tasks`. */
export function submissionEndpoint({ baseUrl, projectId, submitUrl }, pageUrl) {
  if (submitUrl) return validateEndpoint(submitUrl, pageUrl);
  if (!projectId || !String(projectId).trim()) throw new Error('Praeforma live review: projectId is required without submitUrl');
  const base = validateEndpoint(baseUrl, pageUrl).replace(/\/$/, '');
  return validateEndpoint(`${base}/api/projects/${encodeURIComponent(projectId)}/revision-tasks`);
}

/**
 * EG-LR-3 table: `done` (2xx: drop from the outbox), `failed` (400 / 404 / 409 / 413 and other 4xx: keep,
 * never resend), `config` (401 / 403: keep until the settings change), `retry` (429, 5xx, 0 = timeout or
 * network error: resend with backoff). A redirect is not followed and counts as `failed`.
 */
export function classifySendStatus(status) {
  if (status >= 200 && status < 300) return 'done';
  if (status === 401 || status === 403) return 'config';
  if (status === 429 || status >= 500 || status === 0) return 'retry';
  return 'failed';
}

/** Backoff before resend number `attempt` (0-based): 5 s, 10 s, 20 s, … at most 1 hour. */
export function retryDelayMs(attempt) {
  const step = Math.max(0, Math.floor(attempt));
  return Math.min(CLIENT_LIMITS.retryMaxMs, CLIENT_LIMITS.retryInitialMs * 2 ** Math.min(step, 30));
}

/** Read a response body as text, at most `max` bytes (anything longer is treated as unreadable). */
export async function readLimitedText(response, max = CLIENT_LIMITS.responseBytes) {
  const reader = response.body?.getReader?.();
  if (!reader) {
    const text = await response.text();
    return new TextEncoder().encode(text).length > max ? null : text;
  }
  const chunks = [];
  let total = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    total += value.length;
    if (total > max) {
      await reader.cancel();
      return null;
    }
    chunks.push(value);
  }
  const bytes = new Uint8Array(total);
  let offset = 0;
  for (const chunk of chunks) {
    bytes.set(chunk, offset);
    offset += chunk.length;
  }
  return new TextDecoder().decode(bytes);
}

/** The only fields the library reads from a response. */
export function pickResult(text) {
  let body;
  try {
    body = JSON.parse(text);
  } catch {
    return {};
  }
  const result = {};
  if (body && typeof body === 'object') {
    const task = body.task;
    if (task && typeof task === 'object' && typeof task.id === 'string') {
      result.task = { id: task.id.slice(0, 128), title: typeof task.title === 'string' ? task.title.slice(0, 300) : '' };
    }
    if (typeof body.replayed === 'boolean') result.replayed = body.replayed;
    if (Array.isArray(body.warnings)) result.warnings = body.warnings.filter((item) => typeof item === 'string').slice(0, 8).map((item) => item.slice(0, 64));
    if (typeof body.error === 'string') result.error = body.error.slice(0, 128);
  }
  return result;
}

/**
 * POST the stored bytes once. Headers come from `headers()` per call and are never stored.
 * Returns `{ outcome, status, task?, replayed?, warnings?, reason? }`.
 */
export async function postSubmission({ url, bytes, headers, fetch: fetcher = globalThis.fetch.bind(globalThis), timeoutMs = CLIENT_LIMITS.requestTimeoutMs }) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), timeoutMs);
  try {
    const extra = (await headers?.()) ?? {};
    const response = await fetcher(url, {
      method: 'POST',
      body: bytes,
      headers: { ...Object.fromEntries(new Headers(extra)), 'content-type': 'application/json' },
      redirect: 'manual',
      credentials: 'same-origin',
      cache: 'no-store',
      signal: controller.signal,
    });
    if (response.type === 'opaqueredirect' || (response.status >= 300 && response.status < 400)) {
      return { outcome: 'failed', status: response.status, reason: 'redirect' };
    }
    const text = await readLimitedText(response);
    const picked = text === null ? {} : pickResult(text);
    const outcome = classifySendStatus(response.status);
    return { outcome, status: response.status, ...picked, ...(outcome === 'done' ? {} : { reason: picked.error ?? `HTTP ${response.status}` }) };
  } catch {
    return { outcome: 'retry', status: 0, reason: controller.signal.aborted ? 'timeout' : 'network' };
  } finally {
    clearTimeout(timer);
  }
}
