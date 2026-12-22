/** Styles of the closed Shadow DOM (design §8.5: the UI does not mix with the app's CSS). */
export const STYLES = `
:host { all: initial; }
* { box-sizing: border-box; font-family: system-ui, -apple-system, "Segoe UI", "Hiragino Sans", "Yu Gothic UI", sans-serif; }
.stage { position: fixed; inset: 0; z-index: 2147483646; cursor: crosshair; outline: none; touch-action: none; }
.stage[hidden] { display: none; }
.stage canvas { position: absolute; inset: 0; width: 100%; height: 100%; }
.stage[data-tool="pen"] { cursor: crosshair; }
.stage[data-tool="eraser"] { cursor: cell; }
.stage[data-tool="layout"] { cursor: default; }
.bar { position: fixed; z-index: 2147483647; min-width: 220px; max-width: 340px; max-height: calc(100vh - 16px); overflow: auto;
  background: #1f2328; color: #f0f3f6; border: 1px solid #3d444d; border-radius: 8px; box-shadow: 0 4px 16px rgba(0,0,0,.35);
  font-size: 12px; line-height: 1.4; padding: 6px; }
.bar[data-anchor="top-left"] { top: 8px; left: 8px; }
.bar[data-anchor="top"] { top: 8px; left: 50%; transform: translateX(-50%); }
.bar[data-anchor="top-right"] { top: 8px; right: 8px; }
.bar[data-anchor="left"] { top: 50%; left: 8px; transform: translateY(-50%); }
.bar[data-anchor="right"] { top: 50%; right: 8px; transform: translateY(-50%); }
.bar[data-anchor="bottom-left"] { bottom: 8px; left: 8px; }
.bar[data-anchor="bottom"] { bottom: 8px; left: 50%; transform: translateX(-50%); }
.bar[data-anchor="bottom-right"] { bottom: 8px; right: 8px; }
.head { display: flex; align-items: center; gap: 4px; cursor: grab; user-select: none; }
.head .title { flex: 1; font-weight: 600; }
.row { display: flex; flex-wrap: wrap; align-items: center; gap: 4px; margin-top: 6px; }
button, select { font: inherit; color: inherit; background: #2d333b; border: 1px solid #444c56; border-radius: 5px; padding: 3px 8px; cursor: pointer; }
button:hover:not(:disabled) { background: #373e47; }
button:disabled, select:disabled { opacity: .5; cursor: not-allowed; }
button[aria-pressed="true"] { background: #b62324; border-color: #da3633; }
button.primary { background: #1f6feb; border-color: #388bfd; }
button.danger { background: #3d1d20; border-color: #da3633; }
.status { margin-top: 6px; color: #9da7b3; display: grid; gap: 2px; }
.status .bad { color: #ff7b72; }
.status .ok { color: #7ee787; }
.note-line { margin-top: 6px; color: #9da7b3; }
.message { margin-top: 6px; color: #f2cc60; }
.list { margin: 6px 0 0; padding: 0; list-style: none; display: grid; gap: 4px; }
.list li { background: #2d333b; border-radius: 5px; padding: 4px; display: grid; gap: 3px; }
.list .label { color: #9da7b3; overflow-wrap: anywhere; }
.list textarea { width: 100%; min-height: 32px; resize: vertical; font: inherit; color: inherit; background: #161b22; border: 1px solid #444c56; border-radius: 4px; padding: 3px; }
.outbox { margin: 4px 0 0; padding: 0; list-style: none; }
.outbox li { display: flex; gap: 4px; align-items: center; color: #ff7b72; }
.editor { position: fixed; z-index: 2147483647; width: 260px; background: #1f2328; color: #f0f3f6; border: 1px solid #da3633; border-radius: 8px; padding: 6px; font-size: 12px; box-shadow: 0 4px 16px rgba(0,0,0,.35); }
.editor[hidden] { display: none; }
.editor textarea { width: 100%; min-height: 48px; resize: vertical; font: inherit; color: inherit; background: #161b22; border: 1px solid #444c56; border-radius: 4px; padding: 4px; }
.editor .row { justify-content: flex-end; }
.collapsed .body { display: none; }
`;
