import React from 'react';
import { LIVE_REVIEW_LIMITS, type LiveReviewAnnotation, type LiveReviewPayloadShot } from '../../../../shared/live-review.ts';

const MAX = LIVE_REVIEW_LIMITS.coordMax;

/** Draws rects and strokes from the structured data when a shot has no image (the image already has them burnt in). */
export function RevisionShotSketch({ shot, annotations, numberOf }: {
  shot: LiveReviewPayloadShot; annotations: LiveReviewAnnotation[]; numberOf: (id: string) => number;
}): React.ReactElement {
  const ratio = shot.viewport.height / shot.viewport.width;
  const height = Math.round(MAX * ratio);
  const y = (value: number) => value * ratio;
  return <svg className="revision-shot-sketch" viewBox={`0 0 ${MAX} ${height}`} role="img"
    aria-label={`ショット ${shot.id} の指摘の位置 (画像なし)`}>
    <rect x={0} y={0} width={MAX} height={height} className="revision-shot-frame" />
    {annotations.map((item) => {
      const number = numberOf(item.id);
      if (item.kind === 'select') {
        const [x, top, w, h] = item.rect;
        return <g key={item.id}>
          <rect x={x} y={y(top)} width={w} height={y(h)} className="revision-mark" />
          <text x={x + 40} y={y(top) + 260} className="revision-mark-number">{number}</text>
        </g>;
      }
      return <g key={item.id}>
        {item.strokes.map((line, index) => {
          const points: string[] = [];
          for (let i = 0; i + 1 < line.length; i += 2) points.push(`${line[i]},${y(line[i + 1]!)}`);
          return <polyline key={index} points={points.join(' ')} className="revision-mark-stroke" />;
        })}
        {item.strokes[0] && <text x={item.strokes[0][0]} y={y(item.strokes[0][1]!)} className="revision-mark-number">{number}</text>}
      </g>;
    })}
  </svg>;
}
