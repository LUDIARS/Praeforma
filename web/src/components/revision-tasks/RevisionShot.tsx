import React from 'react';
import type {
  LiveReviewAnnotation, LiveReviewPayloadShot, RevisionTaskImageRef,
} from '../../../../shared/live-review.ts';
import { useRevisionImage } from './useRevisionImage.ts';
import { RevisionShotSketch } from './RevisionShotSketch.tsx';

function targetText(item: LiveReviewAnnotation): string {
  if (item.kind !== 'select' || !item.target) return item.kind === 'pen' ? '赤ペン' : '選択';
  const { kind, label, path, id } = item.target;
  return [kind, label, path ?? id].filter(Boolean).join(' / ');
}

/** One shot: its image (or a sketch when there is none) and its annotations. Every text is rendered as text (PF-LR-5). */
export function RevisionShot({ shot, annotations, image, numberOf, canEdit, onDeleteImage }: {
  shot: LiveReviewPayloadShot;
  annotations: LiveReviewAnnotation[];
  image: RevisionTaskImageRef | undefined;
  numberOf: (id: string) => number;
  canEdit: boolean;
  onDeleteImage: (shotId: string) => void;
}): React.ReactElement {
  const loaded = useRevisionImage(image?.url ?? null);
  const scene = shot.scene?.name || shot.scene?.layoutId || shot.scene?.frameId || '(シーン不明)';
  return <section className="revision-shot" aria-label={`ショット ${shot.id}`}>
    <h4>{scene} <span className="revision-meta">{shot.viewport.width}×{shot.viewport.height}
      {shot.frame !== undefined && ` / frame ${shot.frame}`}{shot.paused ? ' / 停止中' : ''}</span></h4>
    {loaded.src
      ? <img className="revision-shot-image" src={loaded.src} alt={`ショット ${shot.id} の画面 (指摘を焼き込み済み)`} />
      : <RevisionShotSketch shot={shot} annotations={annotations} numberOf={numberOf} />}
    {image?.deletedAt && <p className="revision-meta">画像は消しました ({image.deletedAt})。</p>}
    {loaded.failed && <p role="alert">画像を読み込めませんでした。構造化データから描いています。</p>}
    {canEdit && image && !image.deletedAt && <button type="button" className="ghost" onClick={() => onDeleteImage(shot.id)}>
      この画像を消す
    </button>}
    <ol className="revision-annotations">
      {annotations.map((item) => <li key={item.id} value={numberOf(item.id)}>
        <span className="revision-kind">{item.kind === 'select' ? '選択' : '赤ペン'}</span>
        <span className="revision-target">{targetText(item)}</span>
        <span className="revision-note">{item.note || '(注釈なし)'}</span>
        {item.kind === 'select' && item.target?.attrs && <details>
          <summary>属性</summary>
          <pre className="revision-attrs">{JSON.stringify(item.target.attrs, null, 2)}</pre>
        </details>}
      </li>)}
    </ol>
  </section>;
}
