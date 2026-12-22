import React from 'react';
import { LIVE_REVIEW_LIMITS, type LiveReviewAnnotation, type LiveReviewPayloadShot } from '../../../../shared/live-review.ts';

const MAX = LIVE_REVIEW_LIMITS.coordMax;

/**
 * Draws rects, strokes and moves from the structured data when a shot has no image (the image already has them burnt in).
 * Layout: the original position dashed, the moved-to position solid, an arrow between their centres. Unknown kinds draw nothing.
 */
export function RevisionShotSketch({ shot, annotations, numberOf }: {
  shot: LiveReviewPayloadShot; annotations: LiveReviewAnnotation[]; numberOf: (id: string) => number;
}): React.ReactElement {
  const ratio = shot.viewport.height / shot.viewport.width;
  const height = Math.round(MAX * ratio);
  const y = (value: number) => value * ratio;
  const markerId = `revision-arrow-${shot.id.replace(/[^A-Za-z0-9_-]/g, '_')}`;
  return <svg className="revision-shot-sketch" viewBox={`0 0 ${MAX} ${height}`} role="img"
    aria-label={`ショット ${shot.id} の指摘の位置 (画像なし)`}>
    <defs>
      <marker id={markerId} viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
        <path d="M 0 0 L 10 5 L 0 10 z" className="revision-mark-arrowhead" />
      </marker>
    </defs>
    <rect x={0} y={0} width={MAX} height={height} className="revision-shot-frame" />
    {annotations.map((item) => {
      const number = numberOf(item.id);
      switch (item.kind) {
        case 'select': {
          const [x, top, w, h] = item.rect;
          return <g key={item.id}>
            <rect x={x} y={y(top)} width={w} height={y(h)} className="revision-mark" />
            <text x={x + 40} y={y(top) + 260} className="revision-mark-number">{number}</text>
          </g>;
        }
        case 'pen':
          return <g key={item.id}>
            {item.strokes.map((line, index) => {
              const points: string[] = [];
              for (let i = 0; i + 1 < line.length; i += 2) points.push(`${line[i]},${y(line[i + 1]!)}`);
              return <polyline key={index} points={points.join(' ')} className="revision-mark-stroke" />;
            })}
            {item.strokes[0] && <text x={item.strokes[0][0]} y={y(item.strokes[0][1]!)} className="revision-mark-number">{number}</text>}
          </g>;
        case 'layout': {
          const [fx, fy, fw, fh] = item.rect;
          const [tx, ty, tw, th] = item.toRect;
          return <g key={item.id}>
            <rect x={fx} y={y(fy)} width={fw} height={y(fh)} className="revision-mark revision-mark-from" />
            <rect x={tx} y={y(ty)} width={tw} height={y(th)} className="revision-mark" />
            <line x1={fx + fw / 2} y1={y(fy + fh / 2)} x2={tx + tw / 2} y2={y(ty + th / 2)}
              className="revision-mark-stroke" markerEnd={`url(#${markerId})`} />
            <text x={tx + 40} y={y(ty) + 260} className="revision-mark-number">{number}</text>
          </g>;
        }
        default: return null;
      }
    })}
  </svg>;
}
