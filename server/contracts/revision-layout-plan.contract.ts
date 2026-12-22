// @spec PF-LR-7 シーンに反映 (位置の計算と既存の保存の道)
import type { planLayoutApply } from '../src/lib/revision-layout-link.ts';
import type { ContractOf } from './contract-types.ts';

const MAX = 10000;
const FAILURES = new Set(['revision_layout_not_linked', 'revision_layout_aspect_mismatch', 'invalid_scene']);

/**
 * C-27: a plan moves exactly the linked element of the shot's frame to round(toRect / 10000 × frame size),
 * leaves every other element as it was and raises the scene revision by one; otherwise it names a known reason.
 */
export default {
  post: (plan, shot, item, scene) => {
    if (!plan.ok) return FAILURES.has(plan.reason) ? true : `unknown failure ${plan.reason}`;
    if (!scene) return 'planned without a scene';
    if (plan.frameId !== shot.scene?.frameId) return 'planned on another frame';
    if (plan.document.canvas.revision !== scene.revision + 1) return 'scene revision is not raised by one';
    const before = scene.document.canvas.elements;
    const after = plan.document.canvas.elements;
    if (before.length !== after.length) return 'element count changed';
    const frame = plan.document.canvas.frames.find((candidate) => candidate.id === plan.frameId);
    if (!frame) return 'frame disappeared';
    const [x, y, w, h] = item.toRect;
    for (let index = 0; index < after.length; index += 1) {
      const was = before[index]!;
      const now = after[index]!;
      if (now.id !== plan.elementId) {
        if (JSON.stringify(now) !== JSON.stringify(was)) return `element ${now.id} changed`;
        continue;
      }
      if (now.frame_id !== plan.frameId) return 'moved element is in another frame';
      if (now.x !== Math.round((x / MAX) * frame.width) || now.y !== Math.round((y / MAX) * frame.height)
        || now.width !== Math.round((w / MAX) * frame.width) || now.height !== Math.round((h / MAX) * frame.height)) {
        return 'moved element is not toRect × frame size';
      }
      const { x: _x, y: _y, width: _w, height: _h, ...rest } = now;
      const { x: _bx, y: _by, width: _bw, height: _bh, ...restBefore } = was;
      if (JSON.stringify(rest) !== JSON.stringify(restBefore)) return 'moved element changed beyond its rect';
    }
    return true;
  },
} satisfies ContractOf<typeof planLayoutApply>;
