import React from 'react';
import {
  REVISION_TASK_STATUSES, REVISION_TASK_STATUS_LABELS, canTransitionRevisionTask, type RevisionTask, type RevisionTaskStatus,
} from '../../../../shared/live-review.ts';
import { revisionTaskApi, revisionTaskError } from '../../lib/revision-tasks-api.ts';

/** Status, assignee, resolution note and external reference, sent with the revision the screen was read at. */
export function RevisionTaskEditor({ pid, task, onSaved }: {
  pid: string; task: RevisionTask; onSaved: () => Promise<void>;
}): React.ReactElement {
  const [status, setStatus] = React.useState<RevisionTaskStatus>(task.status);
  const [assignee, setAssignee] = React.useState(task.assignee ?? '');
  const [note, setNote] = React.useState(task.resolutionNote);
  const [externalRef, setExternalRef] = React.useState(task.externalRef ?? '');
  const [error, setError] = React.useState<string | null>(null);
  const [saving, setSaving] = React.useState(false);
  const choices = REVISION_TASK_STATUSES.filter((item) => item === task.status || canTransitionRevisionTask(task.status, item));
  async function save(event: React.FormEvent): Promise<void> {
    event.preventDefault();
    setSaving(true); setError(null);
    try {
      await revisionTaskApi.patch(pid, task.id, {
        expectedRevision: task.revision, status, assignee: assignee.trim() || null, resolutionNote: note,
        externalRef: externalRef.trim() || null,
      });
      await onSaved();
    } catch (caught) { setError(revisionTaskError(caught)); } finally { setSaving(false); }
  }
  return <form className="revision-editor" onSubmit={(event) => { void save(event); }}>
    <label>状態
      <select value={status} onChange={(event) => setStatus(event.target.value as RevisionTaskStatus)}>
        {choices.map((item) => <option key={item} value={item}>{REVISION_TASK_STATUS_LABELS[item]}</option>)}
      </select>
    </label>
    <label>担当 <input value={assignee} maxLength={128} onChange={(event) => setAssignee(event.target.value)} /></label>
    <label>外部参照 <input value={externalRef} maxLength={256} placeholder="actio:<task-id>"
      onChange={(event) => setExternalRef(event.target.value)} /></label>
    <label>対応メモ <textarea value={note} maxLength={4000} rows={3} onChange={(event) => setNote(event.target.value)} /></label>
    <div className="simple-actions"><button type="submit" className="primary" disabled={saving}>保存</button></div>
    {error && <p role="alert">{error}</p>}
  </form>;
}
