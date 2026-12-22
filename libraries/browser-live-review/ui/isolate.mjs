/**
 * Keep the library's key and pointer events inside its Shadow DOM (design §8.5): every such event that
 * reaches the shadow host stops there. Listeners the app registered on window in the capture phase run
 * before this; those apps implement `host.setInputCapture` (§5.4).
 */
export const ISOLATED_EVENTS = Object.freeze([
  'keydown', 'keyup', 'keypress', 'beforeinput', 'input', 'compositionstart', 'compositionupdate', 'compositionend',
  'pointerdown', 'pointermove', 'pointerup', 'pointercancel', 'pointerover', 'pointerout', 'pointerenter', 'pointerleave',
  'mousedown', 'mousemove', 'mouseup', 'mouseover', 'mouseout', 'click', 'dblclick', 'contextmenu', 'auxclick',
  'wheel', 'touchstart', 'touchmove', 'touchend', 'touchcancel', 'focusin', 'focusout', 'paste', 'copy', 'cut',
]);

/** Install the stoppers on `hostElement`; returns a function that removes them. */
export function isolateEvents(hostElement) {
  const stop = (event) => event.stopPropagation();
  for (const type of ISOLATED_EVENTS) hostElement.addEventListener(type, stop);
  return () => {
    for (const type of ISOLATED_EVENTS) hostElement.removeEventListener(type, stop);
  };
}
