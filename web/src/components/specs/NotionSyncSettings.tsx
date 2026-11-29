import React from 'react';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { ApiError } from '../../lib/api.ts';
import { notionSyncApi, type NotionSyncConfig } from '../../lib/notion-sync-api.ts';

const emptyConfig: NotionSyncConfig = { dataSourceId: '', team: '', autoSync: false };
const statusLabels: Record<string, string> = {
  idle: '未実行',
  ok: '同期完了',
  invalid_notion_settings: 'データソース ID とチーム名を確認してください。',
  notion_board_team_in_use: 'このデータソースとチームは別のプロジェクトで使用中です。',
  notion_token_unconfigured: 'サーバーの Notion トークンが未設定です。',
  notion_sync_busy: '同期の実行中です。',
  notion_rate_limited: 'Notion の呼び出し上限に達しました。',
  notion_delivery_held: '確認が必要な配送が残っています。',
  notion_outcome_uncertain: 'Notion の応答を確認できませんでした。再実行時に照合します。',
  notion_rejected: 'Notion が要求を拒否しました。接続設定と権限を確認してください。',
};

function errorText(error: ApiError): string {
  const code = (error.body as { error?: string } | undefined)?.error ?? '';
  return statusLabels[code] ?? '同期設定を更新できませんでした。';
}

export function NotionSyncSettings({ pid }: { pid: string }): React.ReactElement | null {
  const client = useQueryClient();
  const queryKey = ['notion-sync-settings', pid];
  const query = useQuery({
    queryKey, queryFn: () => notionSyncApi.status(pid),
    retry: (attempt, error) => (error as ApiError).status !== 403 && attempt < 2,
  });
  const [draft, setDraft] = React.useState<NotionSyncConfig | null>(null);
  const config = draft ?? query.data?.config ?? emptyConfig;
  const save = useMutation({
    mutationFn: () => notionSyncApi.save(pid, config),
    onSuccess: (value) => { client.setQueryData(queryKey, value); setDraft(null); },
  });
  const run = useMutation({
    mutationFn: () => notionSyncApi.run(pid),
    onSettled: async () => {
      await Promise.all([
        client.invalidateQueries({ queryKey }),
        client.invalidateQueries({ queryKey: ['spec-fragments', pid] }),
        client.invalidateQueries({ queryKey: ['spec-fragment-counts', pid] }),
      ]);
    },
  });
  if ((query.error as ApiError | null)?.status === 403) return null;

  const status = query.data;
  const busy = save.isPending || run.isPending;
  const error = (save.error ?? run.error) as ApiError | null;
  const lastStatus = status?.lastStatus ?? 'idle';
  const result = run.data;
  return <section className="panel">
    <h3>Notion タスクボード同期</h3>
    {query.isPending && <p role="status">設定を読み込んでいます。</p>}
    {query.isError && <p role="alert">設定を取得できませんでした。 <button type="button" onClick={() => void query.refetch()}>再取得</button></p>}
    {status && <>
      <form onSubmit={(event) => { event.preventDefault(); run.reset(); save.mutate(); }}>
        <fieldset disabled={busy}>
          <label>データソース ID
            <input required value={config.dataSourceId} onChange={(event) => setDraft({ ...config, dataSourceId: event.target.value })} />
          </label>
          <label>チーム
            <input required maxLength={100} value={config.team} onChange={(event) => setDraft({ ...config, team: event.target.value })} />
          </label>
          <label><input type="checkbox" checked={config.autoSync}
            onChange={(event) => setDraft({ ...config, autoSync: event.target.checked })} /> 定期同期</label>
          {config.autoSync && !status.periodicEnabled && <p>サーバー側の定期同期は無効です。</p>}
          <div className="simple-actions">
            <button type="submit" className="primary" disabled={draft === null}>設定を保存</button>
            <button type="button" disabled={!status.config || !status.tokenConfigured || draft !== null}
              onClick={() => { save.reset(); run.mutate(); }}>{run.isPending ? '同期中…' : '今すぐ同期'}</button>
          </div>
        </fieldset>
      </form>
      {!status.tokenConfigured && <p role="status">{statusLabels.notion_token_unconfigured}</p>}
      <p role="status">{status.lastRunAt && <>{new Date(status.lastRunAt).toLocaleString('ja-JP')} · </>}
        {statusLabels[lastStatus] ?? lastStatus.replace(/^notion_http_(\d+)$/, 'Notion HTTP $1')}
        {status.retryAt && <> · 再実行可能時刻 {new Date(status.retryAt).toLocaleString('ja-JP')}</>}
      </p>
      {result && <p role="status">取込 {result.imported} 件、公開 {result.published} 件、処理結果 {result.reported} 件、保留 {result.held} 件
        {result.rejectedStatus && <> · Notion HTTP {result.rejectedStatus}</>}</p>}
      {status.uncertain.length > 0 && <details>
        <summary>応答不明の配送 ({status.uncertain.length})</summary>
        <ul>{status.uncertain.map((item) => <li key={`${item.kind}:${item.entityId}`}>
          {item.kind} {item.entityId}{item.pageId && <> · Notion {item.pageId}</>}
        </li>)}</ul>
      </details>}
      {error && <p role="alert">{errorText(error)}</p>}
    </>}
  </section>;
}
