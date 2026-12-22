import { req, getToken, type ApiError } from './api.ts';
import type {
  RevisionTask, RevisionTaskCounts, RevisionTaskDetail, RevisionTaskPatch, RevisionTaskStatus,
} from '../../../shared/live-review.ts';

const root = (pid: string) => `/api/projects/${encodeURIComponent(pid)}/revision-tasks`;
const task = (pid: string, tid: string) => `${root(pid)}/${encodeURIComponent(tid)}`;

export interface RevisionTaskList { items: RevisionTask[]; hasMore: boolean; counts: RevisionTaskCounts; canEdit: boolean }

export const revisionTaskApi = {
  list: (pid: string, filter: { status?: RevisionTaskStatus; limit?: number; offset?: number } = {}) => {
    const query = new URLSearchParams();
    if (filter.status) query.set('status', filter.status);
    if (filter.limit) query.set('limit', String(filter.limit));
    if (filter.offset) query.set('offset', String(filter.offset));
    const text = query.toString();
    const suffix = text ? `?${text}` : '';
    return req<RevisionTaskList>(`${root(pid)}${suffix}`);
  },
  detail: (pid: string, tid: string) => req<RevisionTaskDetail & { canEdit: boolean }>(task(pid, tid)),
  patch: (pid: string, tid: string, patch: RevisionTaskPatch) =>
    req<{ task: RevisionTask }>(task(pid, tid), { method: 'PATCH', body: JSON.stringify(patch) }),
  deleteImage: (pid: string, tid: string, shotId: string) =>
    req<{ deleted: boolean }>(`${task(pid, tid)}/images/${encodeURIComponent(shotId)}`, { method: 'DELETE' }),
};

/** Image bytes through the same auth as the API (an <img src> cannot send the bearer token). */
export async function fetchRevisionImage(url: string, signal?: AbortSignal): Promise<Blob> {
  const headers = new Headers();
  const token = getToken();
  if (token) headers.set('authorization', `Bearer ${token}`);
  const response = await fetch(url, { headers, cache: 'no-store', signal });
  if (!response.ok) throw Object.assign(new Error(`HTTP ${response.status}`), { status: response.status });
  return response.blob();
}

export function revisionTaskError(error: unknown): string {
  const e = error as ApiError;
  const code = (e.body as { error?: string } | undefined)?.error;
  if (code === 'revision_task_revision_conflict') return '他の操作が先に更新しました。最新の内容を読み込み直してください。';
  if (code === 'revision_task_invalid_transition') return 'この状態へは変えられません。';
  if (code === 'revision_task_not_found' || code === 'revision_task_image_not_found') return '対象が見つかりません。';
  if (e.status === 403) return 'この操作を行う権限がありません。';
  return '処理できませんでした。入力は残っています。';
}
