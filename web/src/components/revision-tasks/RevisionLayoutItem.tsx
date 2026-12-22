import React from 'react';
import {
  formatLayoutRect, layoutDelta, layoutRects, type LayoutAppliedEntry, type LayoutLink, type LiveReviewLayoutAnnotation,
} from '../../../../shared/live-review.ts';
import { LAYOUT_BLOCKER_TEXT } from '../../lib/revision-tasks-api.ts';

const signed = (value: number) => (value > 0 ? `+${value}` : String(value));

/**
 * Before / after of a layout annotation with Δx・Δy・Δw・Δh, and "シーンに反映" when it links to a Pf scene element
 * (§6). The button is offered only on a person's request path; otherwise the reason is shown as text.
 */
export function RevisionLayoutItem({ item, link, applied, canApply, busy, onApply }: {
  item: LiveReviewLayoutAnnotation;
  link: LayoutLink | undefined;
  applied: LayoutAppliedEntry | undefined;
  canApply: boolean;
  busy: boolean;
  onApply: (item: LiveReviewLayoutAnnotation, link: Extract<LayoutLink, { linked: true }>) => void;
}): React.ReactElement {
  const { from, to, unit } = layoutRects(item);
  const delta = layoutDelta(item);
  const linked = link?.linked ? link : null;
  return <div className="revision-layout-values">
    <span>{formatLayoutRect(from)} → {formatLayoutRect(to)}{unit ? ` ${unit}` : ' (正規化値 0..10000)'}</span>
    <span className="revision-meta">Δx {signed(delta.dx)} / Δy {signed(delta.dy)} / Δw {signed(delta.dw)} / Δh {signed(delta.dh)}</span>
    {applied && <span className="revision-meta">シーンに反映済み (シーンの版 {applied.sceneRevision}、{applied.appliedAt})</span>}
    {!applied && linked && canApply && <button type="button" className="ghost" disabled={busy}
      onClick={() => onApply(item, linked)}>シーンに反映</button>}
    {!applied && linked && !canApply && <span className="revision-meta">シーンの部品 {linked.elementId} に結び付いています (反映はシーンを編集できる人が行います)。</span>}
    {!applied && link && !link.linked && <span className="revision-meta">{LAYOUT_BLOCKER_TEXT[link.reason]}</span>}
  </div>;
}
