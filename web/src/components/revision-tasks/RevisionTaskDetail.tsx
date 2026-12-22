import React from 'react';
import { useQuery, useQueryClient } from '@tanstack/react-query';
import {
  REVISION_TASK_STATUS_LABELS, type LayoutLink, type LiveReviewLayoutAnnotation,
} from '../../../../shared/live-review.ts';
import { revisionTaskApi, revisionTaskError } from '../../lib/revision-tasks-api.ts';
import { RevisionShot } from './RevisionShot.tsx';
import { sceneQueryKey } from '../scene-editor/useSceneLayerSources.ts';
import { RevisionTaskEditor } from './RevisionTaskEditor.tsx';

const isLink = (value: string) => /^https?:\/\//i.test(value);

export function RevisionTaskDetail({ pid, tid }: { pid: string; tid: string }): React.ReactElement {
  const client = useQueryClient();
  const query = useQuery({ queryKey: ['revision-task', pid, tid], queryFn: () => revisionTaskApi.detail(pid, tid) });
  const [error, setError] = React.useState<string | null>(null);
  const [applying, setApplying] = React.useState<string | null>(null);
  const refresh = async () => {
    await Promise.all([client.invalidateQueries({ queryKey: ['revision-task', pid, tid] }),
      client.invalidateQueries({ queryKey: ['revision-tasks', pid] })]);
  };
  if (query.isPending) return <p role="status">読み込み中…</p>;
  if (query.isError) return <p role="alert">取得できませんでした。</p>;
  const { task, payload, images, canEdit, layoutLinks = {}, canApplyLayout = false } = query.data;
  const order = new Map(payload.annotations.map((item, index) => [item.id, index + 1]));
  const numberOf = (id: string) => order.get(id) ?? 0;
  async function deleteImage(shotId: string): Promise<void> {
    if (!window.confirm('この画像を消します。指摘と構造化データは残ります。')) return;
    setError(null);
    try { await revisionTaskApi.deleteImage(pid, tid, shotId); await refresh(); } catch (caught) { setError(revisionTaskError(caught)); }
  }
  // PF-LR-6: the scene changes only when a person presses this; the task status stays as it is.
  async function applyLayout(item: LiveReviewLayoutAnnotation, link: Extract<LayoutLink, { linked: true }>): Promise<void> {
    if (!window.confirm(`指摘 ${numberOf(item.id)} の動かした先を、シーンの部品 ${link.elementId} の位置にします。`)) return;
    setError(null); setApplying(item.id);
    try {
      await revisionTaskApi.applyLayout(pid, tid, item.id, { expectedRevision: task.revision, expectedSceneRevision: link.sceneRevision });
      await Promise.all([refresh(), client.invalidateQueries({ queryKey: sceneQueryKey(pid, link.layoutId) })]);
    } catch (caught) { setError(revisionTaskError(caught)); } finally { setApplying(null); }
  }
  const layout = { layoutLinks, layoutApplied: task.layoutApplied ?? [], canApplyLayout, applying,
    onApplyLayout: (item: LiveReviewLayoutAnnotation, link: Extract<LayoutLink, { linked: true }>) => { void applyLayout(item, link); } };
  return <article className="revision-detail" aria-label="仕様修正タスクの詳細">
    <h3>{task.title}</h3>
    <p className="revision-meta">
      {REVISION_TASK_STATUS_LABELS[task.status]} / {task.app.name}{task.app.build ? ` ${task.app.build}` : ''} ({task.app.platform}, {task.app.engine})
      {' / '}登録 {task.createdAt}{task.resolvedAt ? ` / 完了 ${task.resolvedAt}` : ''}
    </p>
    <p className="revision-meta">
      断片: {task.fragmentId ?? 'なし'}
      {task.externalRef && <> / 外部参照: {isLink(task.externalRef)
        ? <a href={task.externalRef} target="_blank" rel="noreferrer noopener">{task.externalRef}</a> : task.externalRef}</>}
    </p>
    {canEdit && <RevisionTaskEditor key={`${task.id}:${task.revision}`} pid={pid} task={task} onSaved={refresh} />}
    {!canEdit && task.resolutionNote && <p className="revision-note">{task.resolutionNote}</p>}
    {error && <p role="alert">{error}</p>}
    {payload.shots.map((shot) => <RevisionShot key={shot.id} shot={shot}
      annotations={payload.annotations.filter((item) => item.shotId === shot.id)}
      image={images.find((item) => item.shotId === shot.id)} numberOf={numberOf} canEdit={canEdit}
      onDeleteImage={(shotId) => { void deleteImage(shotId); }} layout={layout} />)}
  </article>;
}
