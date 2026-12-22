/**
 * Toolbar settings (design §6.1): position (snapped to the four corners and the edge centres),
 * collapsed or not, and「修正で自動停止」(default on). Kept in localStorage; no tokens or URLs.
 */
const KEY = 'praeforma-live-review:settings';
export const ANCHORS = Object.freeze(['top-left', 'top', 'top-right', 'left', 'right', 'bottom-left', 'bottom', 'bottom-right']);
const DEFAULTS = Object.freeze({ anchor: 'top-right', collapsed: false, autoPause: true });

/** Nearest anchor for a drop point (x, y) in a window of width × height (the centre cell goes to the top). */
export function snapAnchor(x, y, width, height) {
  const column = x < width / 3 ? 0 : x > (width * 2) / 3 ? 2 : 1;
  const row = y < height / 3 ? 0 : y > (height * 2) / 3 ? 2 : 1;
  const grid = [['top-left', 'top', 'top-right'], ['left', 'top', 'right'], ['bottom-left', 'bottom', 'bottom-right']];
  return grid[row][column];
}

export function loadSettings(storage = globalThis.localStorage) {
  try {
    const value = JSON.parse(storage?.getItem(KEY) ?? 'null');
    return {
      anchor: ANCHORS.includes(value?.anchor) ? value.anchor : DEFAULTS.anchor,
      collapsed: typeof value?.collapsed === 'boolean' ? value.collapsed : DEFAULTS.collapsed,
      autoPause: typeof value?.autoPause === 'boolean' ? value.autoPause : DEFAULTS.autoPause,
    };
  } catch {
    return { ...DEFAULTS };
  }
}

export function saveSettings(settings, storage = globalThis.localStorage) {
  try {
    storage?.setItem(KEY, JSON.stringify({ anchor: settings.anchor, collapsed: settings.collapsed, autoPause: settings.autoPause }));
  } catch {
    // Storage may be unavailable (private mode); the settings then last for this page only.
  }
}
