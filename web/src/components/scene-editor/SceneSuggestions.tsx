import React from 'react';
import { useMutation, useQuery } from '@tanstack/react-query';
import { sceneApi } from '../../lib/scene-editor-api.ts';
import type { CanvasElement, UxCanvasDocument } from '../../lib/ux-design-api.ts';

function kind(shape: string): CanvasElement['kind'] {
  if (['button','linked-button','draft-button','toggle'].includes(shape)) return 'button';
  if (shape === 'listbox') return 'list';
  return shape === 'image' || shape === 'input' || shape === 'text' ? shape : 'box';
}

export function SceneSuggestions({ pid, lid, canvas, onChange, disabled }: {
  pid: string; lid: string; canvas: UxCanvasDocument; onChange: (next: UxCanvasDocument) => void; disabled: boolean;
}) {
  const query = useQuery({ queryKey: ['scene-required-parts', pid, lid], queryFn: () => sceneApi.parts(pid,lid) });
  const [chosen, setChosen] = React.useState('');
  const frame = canvas.frames.find(f => f.id === chosen) ?? canvas.frames[0];
  const parts = new Map<string, { label: string; shape: string; specs: string[] }>();
  const textParts = useMutation({mutationFn:()=>sceneApi.suggest(pid,lid)});
  for (const row of [...(query.data ?? []), ...(textParts.data ?? [])]) {
    if (row.id.startsWith('suggested-') && ((query.data ?? []).some(p => p.label === row.label)
      || canvas.elements.some(e => e.frame_id === frame?.id && e.label === row.label))) continue;
    if (canvas.elements.some(e => e.frame_id === frame?.id && (e.dynamic?.source === row.id || e.label === row.label))) continue;
    const part = parts.get(row.id) ?? { label: row.label, shape: row.shape, specs: [] };
    part.specs.push(row.spec);
    parts.set(row.id, part);
  }
  return <section className="panel"><h3>シーンサジェスター</h3>
    {frame && <label>配置する画面 <select value={frame.id} onChange={e => setChosen(e.target.value)}>
      {canvas.frames.map(f => <option key={f.id} value={f.id}>{f.name}</option>)}</select></label>}
    <button disabled={disabled || textParts.isPending} onClick={()=>textParts.mutate()}>
      {textParts.isPending ? '仕様本文を確認中…' : '仕様本文からもAIで候補を探す'}</button>
    {textParts.isError && <p role="alert">仕様本文を解析できませんでした。</p>}
    {query.isPending && <p>仕様を確認中…</p>}
    {query.isError && <p role="alert">仕様を取得できませんでした。<button onClick={() => void query.refetch()}>再取得</button></p>}
    {query.isSuccess && !parts.size && <p>この画面に追加できる部品候補はありません。</p>}
    {[...parts].map(([id, part]) => <p key={id}><strong>{part.label}</strong> — {part.specs.join('、')} <button disabled={disabled || !frame || canvas.elements.length >= 5000} onClick={() => {
      if (!frame) return;
      const element: CanvasElement = { id: crypto.randomUUID(), frame_id: frame.id, kind: kind(part.shape), label: part.label.slice(0,300),
        x: 0, y: 0, width: Math.min(frame.width,160), height: Math.min(frame.height,64), sample_text: null,
        dynamic: { enabled: false, source: id, update_condition: null }, follow: null };
      onChange({ ...canvas, elements: [...canvas.elements, element] });
    }}>表示に追加</button></p>)}
  </section>;
}
