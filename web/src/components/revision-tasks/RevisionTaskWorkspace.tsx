import '../../styles/revision-tasks.css';
import React from 'react';
import { useQuery } from '@tanstack/react-query';
import {
  REVISION_TASK_STATUSES, REVISION_TASK_STATUS_LABELS, type RevisionTaskStatus,
} from '../../../../shared/live-review.ts';
import { revisionTaskApi } from '../../lib/revision-tasks-api.ts';
import { RevisionTaskDetail } from './RevisionTaskDetail.tsx';

const PAGE = 50;

/** Live review revision tasks: filter by status, read a task, update it (spec/feature/live-review.md §4). */
export function RevisionTaskWorkspace({ pid }: { pid: string }): React.ReactElement {
  const [status, setStatus] = React.useState<RevisionTaskStatus | ''>('open');
  const [offset, setOffset] = React.useState(0);
  const [selected, setSelected] = React.useState<string | null>(null);
  const query = useQuery({
    queryKey: ['revision-tasks', pid, status, offset],
    queryFn: () => revisionTaskApi.list(pid, { status: status || undefined, limit: PAGE, offset }),
  });
  const current = selected ?? query.data?.items[0]?.id ?? null;
  return <section className="panel revision-workspace">
    <h3>仕様修正</h3>
    <p>動いているアプリの画面から送られた指摘です。画像はアプリの画面がそのまま写っています。</p>
    <div className="simple-actions" role="group" aria-label="状態で絞り込む">
      {(['', ...REVISION_TASK_STATUSES] as const).map((item) => <button key={item || 'all'} type="button"
        aria-pressed={status === item} className={status === item ? 'primary' : 'ghost'}
        onClick={() => { setStatus(item); setOffset(0); setSelected(null); }}>
        {item ? REVISION_TASK_STATUS_LABELS[item] : 'すべて'}
        {item && query.data ? ` (${query.data.counts[item]})` : ''}
      </button>)}
    </div>
    {query.isPending && <p role="status">読み込み中…</p>}
    {query.isError && <p role="alert">取得できませんでした。<button type="button" onClick={() => { void query.refetch(); }}>再取得</button></p>}
    {query.isSuccess && query.data.items.length === 0 && <p>該当する仕様修正タスクはありません。</p>}
    {query.isSuccess && query.data.items.length > 0 && <div className="revision-layout">
      <table className="revision-list">
        <thead><tr><th>題名</th><th>シーン</th><th>指摘</th><th>登録</th><th>担当</th><th>外部参照</th></tr></thead>
        <tbody>
          {query.data.items.map((task) => <tr key={task.id} aria-selected={task.id === current}
            className={task.id === current ? 'selected' : undefined}>
            <td><button type="button" className="link" onClick={() => setSelected(task.id)}>{task.title}</button>
              <span className="revision-meta"> {REVISION_TASK_STATUS_LABELS[task.status]}</span></td>
            <td>{task.sceneName ?? '—'}</td>
            <td>{task.annotationCount}</td>
            <td>{task.createdAt.slice(0, 16).replace('T', ' ')}</td>
            <td>{task.assignee ?? '—'}</td>
            <td>{task.externalRef ?? '—'}</td>
          </tr>)}
        </tbody>
      </table>
      <div className="simple-actions">
        <button type="button" className="ghost" disabled={offset === 0} onClick={() => setOffset(Math.max(0, offset - PAGE))}>前へ</button>
        <button type="button" className="ghost" disabled={!query.data.hasMore} onClick={() => setOffset(offset + PAGE)}>次へ</button>
      </div>
      {current && <RevisionTaskDetail key={current} pid={pid} tid={current} />}
    </div>}
  </section>;
}
