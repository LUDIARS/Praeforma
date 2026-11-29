import { AppError } from './errors.ts';
import { NotionBoard, type NotionSettingsInput } from './notion-board.ts';
import { NotionHttp, NotionRequestError } from './notion-http.ts';
import { syncNotionBoard, type NotionSyncResult } from './notion-sync-pass.ts';
import { withNotionProjectLock } from './notion-project-lock.ts';
import {
  automaticNotionSettings, canSyncNotion, readNotionSettings, saveNotionRun, writeNotionSettings,
} from '../db/notion-sync-settings.ts';
import { releaseNotionCreate, uncertainNotionDeliveries, type NotionOutboxKey } from '../db/notion-outbox.ts';

export function notionIntervalMs(value: string | undefined): number {
  if (!value || value === '0') return 0;
  if (!/^\d+$/.test(value) || Number(value) > 2147483)
    throw new Error('Invalid PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS');
  return Number(value) * 1000;
}

export class NotionSync {
  private readonly http: NotionHttp | null;

  constructor(
    private readonly publicUrl: URL, token: string | undefined, private readonly intervalMs: number,
    send?: typeof fetch, private readonly now: () => number = Date.now,
  ) {
    this.http = token?.trim() ? new NotionHttp(token.trim(), send, now) : null;
  }

  async status(pid: string) {
    const stored = await readNotionSettings(pid);
    return {
      config: stored && { dataSourceId: stored.dataSourceId, team: stored.team, autoSync: stored.autoSync },
      tokenConfigured: this.http !== null,
      periodicEnabled: this.intervalMs > 0,
      lastStatus: stored?.lastStatus ?? 'idle',
      lastRunAt: stored?.lastRunAt ?? null,
      retryAt: stored?.retryAt ?? null,
      uncertain: stored ? await uncertainNotionDeliveries(pid, stored.dataSourceId) : [],
    };
  }

  async configure(pid: string, actor: string, input: NotionSettingsInput) {
    await withNotionProjectLock(pid, async () => {
      if (!await canSyncNotion(pid, actor)) throw AppError.forbidden('role_required');
      await writeNotionSettings(pid, actor, input);
    });
    return this.status(pid);
  }

  async allowRetry(pid: string, actor: string, kind: NotionOutboxKey['kind'], entityId: string): Promise<void> {
    await withNotionProjectLock(pid, async () => {
      if (!await canSyncNotion(pid, actor)) throw AppError.forbidden('role_required');
      const config = await readNotionSettings(pid);
      if (!config) throw AppError.conflict('notion_board_unconfigured');
      const waiting = await uncertainNotionDeliveries(pid, config.dataSourceId);
      if (!waiting.some((item) => item.kind === kind && item.entityId === entityId))
        throw AppError.notFound('notion_delivery_not_held');
      await releaseNotionCreate({ projectId: pid, dataSourceId: config.dataSourceId, kind, entityId });
    });
  }

  async run(pid: string, actor: string, periodic = false): Promise<NotionSyncResult | null> {
    return withNotionProjectLock(pid, async () => {
      const stored = await readNotionSettings(pid);
      if (!stored) throw AppError.conflict('notion_board_unconfigured');
      if (periodic && (!stored.autoSync || actor !== stored.actorId)) return null;
      if (!await canSyncNotion(pid, actor)) throw AppError.forbidden('role_required');
      if (!this.http) {
        await saveNotionRun(pid, 'notion_token_unconfigured', stored.retryAt);
        throw AppError.conflict('notion_token_unconfigured');
      }
      if (stored.retryAt && Date.parse(stored.retryAt) > this.now())
        throw new AppError('notion_rate_limited', 429, { retryAt: stored.retryAt });

      let result: NotionSyncResult;
      try {
        result = await syncNotionBoard(new NotionBoard(this.http, stored.dataSourceId), this.publicUrl, stored, actor);
      } catch (error) {
        if (error instanceof NotionRequestError) {
          if (error.failure.kind === 'rate_limited') {
            const retryAt = new Date(error.failure.retryAt).toISOString();
            await saveNotionRun(pid, 'notion_rate_limited', retryAt);
            throw new AppError('notion_rate_limited', 429, { retryAt });
          }
          if (error.failure.kind === 'rejected') {
            await saveNotionRun(pid, `notion_http_${error.failure.status}`, null);
            throw new AppError('notion_rejected', 502, { status: error.failure.status });
          }
          await saveNotionRun(pid, 'notion_outcome_uncertain', null);
          throw new AppError('notion_outcome_uncertain', 502);
        }
        await saveNotionRun(pid, 'notion_sync_failed', null);
        throw AppError.internal('notion_sync_failed');
      }
      const status = result.rejectedStatus !== null ? `notion_http_${result.rejectedStatus}`
        : result.held > 0 ? 'notion_delivery_held' : 'ok';
      await saveNotionRun(pid, status, null);
      return result;
    });
  }

  start(): () => void {
    if (!this.intervalMs || !this.http) return () => {};
    let running = false;
    let stopped = false;
    const timer = setInterval(async () => {
      if (running || stopped) return;
      running = true;
      try {
        for (const item of await automaticNotionSettings()) {
          if (stopped) break;
          try { await this.run(item.projectId, item.actorId, true); }
          catch (error) {
            // The API exposes each project's upstream status, and request payloads are private.
            if (!(error instanceof AppError)) console.warn('[notion-sync] periodic project sync failed');
          }
        }
      } catch {
        console.warn('[notion-sync] periodic settings lookup failed');
      } finally {
        running = false;
      }
    }, this.intervalMs).unref();
    return () => { stopped = true; clearInterval(timer); };
  }
}
