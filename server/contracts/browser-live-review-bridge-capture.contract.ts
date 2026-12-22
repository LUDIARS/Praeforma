// @spec live-review §8.5 Ergo C bridge (ergo_lr_capture_poll: 1 ready, 0 pending, -1 none / failed)
import type { captureStep } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-43: 0 keeps polling, 1 with a positive size is ready, anything else ends the capture as failed. */
export default {
  post: (step, code, width, height) => {
    const expected = code === 0 ? 'pending' : code === 1 && width > 0 && height > 0 ? 'ready' : 'failed';
    return step === expected ? true : `expected ${expected}`;
  },
} satisfies ContractOf<typeof captureStep>;
