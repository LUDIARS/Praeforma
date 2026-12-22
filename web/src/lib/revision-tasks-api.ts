import { req, getToken, type ApiError } from './api.ts';
import type { LayoutApplyBlocker } from '../../../shared/live-review.ts';
import type {
  LayoutApplyRequest, RevisionTask, RevisionTaskCounts, RevisionTaskDetail, RevisionTaskPatch, RevisionTaskStatus,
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
  applyLayout: (pid: string, tid: string, aid: string, body: LayoutApplyRequest) =>
    req<{ task: RevisionTask; layoutId: string; elementId: string }>(
      `${task(pid, tid)}/annotations/${encodeURIComponent(aid)}/apply-to-scene`, { method: 'POST', body: JSON.stringify(body) }),
  deleteImage: (pid: string, tid: string, shotId: string) =>
    req<{ deleted: boolean }>(`${task(pid, tid)}/images/${encodeURIComponent(shotId)}`, { method: 'DELETE' }),
};

/** Why "シーンに反映" is not offered or was refused (§6). */
export const LAYOUT_BLOCKER_TEXT: Record<LayoutApplyBlocker, string> = {
  revision_layout_not_linked: 'Pf のシーンの部品に結び付いていません (シーン・フレーム・部品のどれかが無いか、候補が 2 つ以上あるか、変形が付いています)。アプリの資源を直してください。',
  revision_layout_aspect_mismatch: 'ショットの画面とシーンのフレームの縦横比が違うため、反映できません。',
  revision_layout_already_applied: 'この指摘はシーンに反映済みです。',
  revision_layout_apply_unavailable: 'この構成ではシーンの書き込みを C++ 版が行うため、C++ 版に移るまで反映できません。',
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
  if (code === 'revision_task_not_found' || code === 'revision_task_image_not_found' || code === 'revision_annotation_not_found') return '対象が見つかりません。';
  if (code && code in LAYOUT_BLOCKER_TEXT) return LAYOUT_BLOCKER_TEXT[code as LayoutApplyBlocker];
  if (code === 'scene_revision_conflict') return 'シーンが先に更新されました。最新の内容を読み込み直してください。シーンもタスクも変えていません。';
  if (code === 'invalid_scene') return '動かした後のシーンが保存の検査を通りません。シーンもタスクも変えていません。';
  if (e.status === 403) return 'この操作を行う権限がありません。';
  return '処理できませんでした。入力は残っています。';
}
