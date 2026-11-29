import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:7f83b2fe */
import augurContract_1c091c0c from '../../contracts/notion-failure.contract.ts'; /* augur-inject:contract-predicate:147a0fc5 */
export type NotionFailure =
  | { kind: 'rate_limited'; retryAt: number }
  | { kind: 'uncertain' }
  | { kind: 'rejected'; status: number };

export function classifyNotionFailure(status: number | null, retryAfter: string | null, now: number): NotionFailure {
  if (status === 429) {
    const seconds = Math.max(1, Number(retryAfter) || 1);
    return { kind: 'rate_limited', retryAt: now + Math.min(seconds * 1000, 8.64e15 - now) };
  }
  if (status === null || status >= 500 || status === 409 || status === 408) return { kind: 'uncertain' };
  return { kind: 'rejected', status };
}
// @ts-expect-error augur-inject
classifyNotionFailure = contract(classifyNotionFailure, { ...augurContract_1c091c0c, contractId: 'C-20', mode: 'observe', sample: 1, where: 'server/src/lib/notion-http.ts:6', rule: 'contract-wrap', id: '1c091c0c' }); /* augur-inject:contract-wrap:1c091c0c */

export class NotionRequestError extends Error {
  constructor(public readonly failure: NotionFailure) {
    super(failure.kind);
  }
}

export class NotionHttp {
  private retryAt = 0;
  constructor(
    private readonly token: string,
    private readonly send: typeof fetch = fetch,
    private readonly now: () => number = Date.now,
  ) {}

  async request<T>(method: string, path: string, body?: unknown): Promise<T> {
    if (this.retryAt > this.now()) throw new NotionRequestError({ kind: 'rate_limited', retryAt: this.retryAt });
    let response: Response;
    try {
      response = await this.send(new URL('/v1' + path, 'https://api.notion.com'), {
        method, redirect: 'error', signal: AbortSignal.timeout(15000),
        headers: {
          Authorization: 'Bearer ' + this.token, 'Notion-Version': '2025-09-03',
          'Content-Type': 'application/json',
        },
        ...(body !== undefined ? { body: JSON.stringify(body) } : {}),
      });
    } catch {
      throw new NotionRequestError(classifyNotionFailure(null, null, this.now()));
    }
    if (!response.ok) {
      const failure = classifyNotionFailure(response.status, response.headers.get('Retry-After'), this.now());
      if (failure.kind === 'rate_limited') this.retryAt = failure.retryAt;
      // Upstream bodies can contain user data. Cancel the unused stream without reading it.
      await response.body?.cancel().catch(() => undefined);
      throw new NotionRequestError(failure);
    }
    try {
      return await response.json() as T;
    } catch {
      throw new NotionRequestError(classifyNotionFailure(null, null, this.now()));
    }
  }
}
