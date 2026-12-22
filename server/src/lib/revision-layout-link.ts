/**
 * Live review "シーンに反映" (spec/feature/live-review.md §6): which Pf scene element a layout annotation is
 * linked to, and the scene document after moving that element to `toRect`. Pure; the route does the I/O.
 */
import {
  LIVE_REVIEW_LIMITS, type LiveReviewLayoutAnnotation, type LiveReviewPayloadShot,
} from '../../../shared/live-review.ts';
import { sceneSaveSchema, type SceneDocument } from '../../../shared/scene-editor.ts';
import type { DesignCanvasDocument } from '../../../shared/design-canvas.ts';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:df4ca94c */
import augurContract_72a21e62 from '../../contracts/revision-layout-plan.contract.ts'; /* augur-inject:contract-predicate:367f484f */

export type CanvasFrame = DesignCanvasDocument['frames'][number];
export type CanvasElement = DesignCanvasDocument['elements'][number];

/** A saved scene document with the revision of its row. */
export interface StoredScene { layoutId: string; revision: number; document: SceneDocument }

export type LinkFailure = 'revision_layout_not_linked' | 'revision_layout_aspect_mismatch';
export type LayoutLinkResult = { ok: true; frame: CanvasFrame; element: CanvasElement } | { ok: false; reason: LinkFailure };
export type LayoutPlan =
  | { ok: true; document: SceneDocument; elementId: string; frameId: string }
  | { ok: false; reason: LinkFailure }
  | { ok: false; reason: 'invalid_scene'; detail: unknown };

/** Aspect ratios of the shot viewport and the frame may differ by at most 1% (§17.5). */
export const LAYOUT_ASPECT_TOLERANCE = 0.01;
/** Keys that would mean the element is transformed, so a rect alone cannot place it (§17.5). */
const TRANSFORM_KEYS = ['rotation', 'rotate', 'scale', 'scaleX', 'scaleY', 'skew', 'transform'];

const isTransformed = (element: CanvasElement): boolean =>
  TRANSFORM_KEYS.some((key) => (element as unknown as Record<string, unknown>)[key] !== undefined);

/**
 * The element of `scene.frameId` whose `dynamic.source` equals `target.id` (exactly one), otherwise the element
 * whose id equals `target.attrs.pfId`. Anything missing, ambiguous or transformed is not linked; a viewport whose
 * aspect differs from the frame by more than 1% is an aspect mismatch.
 */
export function findLayoutLink(shot: LiveReviewPayloadShot, item: LiveReviewLayoutAnnotation, scene: StoredScene | null): LayoutLinkResult {
  const notLinked = { ok: false, reason: 'revision_layout_not_linked' } as const;
  const layoutId = shot.scene?.layoutId;
  const frameId = shot.scene?.frameId;
  if (!scene || !layoutId || !frameId || scene.layoutId !== layoutId) return notLinked;
  const frame = scene.document.canvas.frames.find((candidate) => candidate.id === frameId);
  if (!frame) return notLinked;
  const inFrame = scene.document.canvas.elements.filter((element) => element.frame_id === frameId);
  const targetId = item.target.id;
  const bySource = targetId === undefined ? [] : inFrame.filter((element) => element.dynamic?.source === targetId);
  let element: CanvasElement | undefined;
  if (bySource.length === 1) element = bySource[0];
  else if (bySource.length === 0) {
    const pfId = item.target.attrs?.pfId;
    element = typeof pfId === 'string' ? inFrame.find((candidate) => candidate.id === pfId) : undefined;
  }
  if (!element || isTransformed(element)) return notLinked;
  const shotAspect = shot.viewport.width / shot.viewport.height;
  const frameAspect = frame.width / frame.height;
  if (Math.abs(shotAspect / frameAspect - 1) > LAYOUT_ASPECT_TOLERANCE) return { ok: false, reason: 'revision_layout_aspect_mismatch' };
  return { ok: true, frame, element };
}

/** `toRect` (0..10000) scaled by the frame size, not by the shot viewport (§17.5). */
export function layoutTargetRect(toRect: readonly [number, number, number, number], frame: Pick<CanvasFrame, 'width' | 'height'>):
  { x: number; y: number; width: number; height: number } {
  const max = LIVE_REVIEW_LIMITS.coordMax;
  const [x, y, w, h] = toRect;
  return {
    x: Math.round((x / max) * frame.width), y: Math.round((y / max) * frame.height),
    width: Math.round((w / max) * frame.width), height: Math.round((h / max) * frame.height),
  };
}

/**
 * The scene document after moving the linked element to `toRect`, at revision + 1, checked by the same schema
 * as a scene save (sceneSaveSchema). Layer references are unchanged by a move; the route checks them separately.
 */
export function planLayoutApply(shot: LiveReviewPayloadShot, item: LiveReviewLayoutAnnotation, scene: StoredScene | null): LayoutPlan {
  const link = findLayoutLink(shot, item, scene);
  if (!link.ok) return link;
  const stored = scene!;
  const placed = layoutTargetRect(item.toRect, link.frame);
  const { revision: _revision, ...canvas } = stored.document.canvas;
  const elements = canvas.elements.map((element) => (element.id === link.element.id ? { ...element, ...placed } : element));
  const parsed = sceneSaveSchema.safeParse({
    canvas: { ...canvas, elements, expected_revision: stored.revision },
    sources: stored.document.sources,
    ...(stored.document.web ? { web: stored.document.web } : {}),
    ...(stored.document.layers ? { layers: stored.document.layers } : {}),
  });
  if (!parsed.success) return { ok: false, reason: 'invalid_scene', detail: parsed.error.flatten() };
  const { expected_revision: expected, ...saved } = parsed.data.canvas;
  const document: SceneDocument = {
    canvas: { ...saved, revision: expected + 1 }, sources: parsed.data.sources,
    ...(parsed.data.web ? { web: parsed.data.web } : {}), ...(parsed.data.layers ? { layers: parsed.data.layers } : {}),
  };
  return { ok: true, document, elementId: link.element.id, frameId: link.frame.id };
}
// @ts-expect-error augur-inject
planLayoutApply = contract(planLayoutApply, { ...augurContract_72a21e62, contractId: 'C-27', mode: 'observe', sample: 1, where: 'server/src/lib/revision-layout-link.ts:75', rule: 'contract-wrap', id: '72a21e62' }); /* augur-inject:contract-wrap:72a21e62 */
