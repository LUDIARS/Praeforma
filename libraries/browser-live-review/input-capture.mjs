/**
 * Input arbitration with the host (design §5.4, §5.5, §8.5): `all` for the whole redline mode (every game
 * input stops: keys, pointer, wheel, touch, gamepad, text) and while a note field has focus, `pointer`
 * while the pointer is over the toolbar, otherwise `none`. The host is told only when the mode changes.
 */

/** Mode for a state `{ redline, noteFocused, overToolbar }`. */
export function inputCaptureMode(state) {
  if (state.redline || state.noteFocused) return 'all';
  return state.overToolbar ? 'pointer' : 'none';
}

/** Tracks the state and calls `setInputCapture(mode)` on changes. `setInputCapture` may be undefined. */
export function createInputCaptureController(setInputCapture) {
  const state = { redline: false, noteFocused: false, overToolbar: false };
  let mode = 'none';
  return {
    get mode() { return mode; },
    update(patch) {
      Object.assign(state, patch);
      const next = inputCaptureMode(state);
      if (next === mode) return mode;
      mode = next;
      try {
        setInputCapture?.(mode);
      } catch {
        // A failing host hook must not break the review UI.
      }
      return mode;
    },
    reset() {
      state.redline = false;
      state.noteFocused = false;
      state.overToolbar = false;
      return this.update({});
    },
  };
}
