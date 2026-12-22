// @spec live-review §7 setInputCapture
import type { inputCaptureMode } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-39: all in the redline mode or while a note field has focus, pointer over the toolbar, none otherwise. */
export default {
  post: (mode, state) => {
    const expected = state.redline || state.noteFocused ? 'all' : state.overToolbar ? 'pointer' : 'none';
    return mode === expected ? true : `expected ${expected}`;
  },
} satisfies ContractOf<typeof inputCaptureMode>;
