// Domain: declared-frontend
// シーンを見本のデータで描く枠の中。親の画面から宣言を受け取り、共通のレンダラで描く。通信はしない (CSP でも止めている)。
"use strict";

let view = null;
const tell = (what) => parent.postMessage(what, "*");

// サービスが自分で描く所 (custom)。描く物はサービスのリポにあるので、場所と渡る値だけを見せる
const standIn = new Proxy({}, { get: (_, name) => (given, { el }) => {
  const words = Object.values(given).find((one) => typeof one === "string" && one.length > 8);
  return el("figure", { class: "pf-stand" }, el("figcaption", {}, `「${String(name)}」: サービスが自分で描く部分`), name === "markdown" && words ? el("p", { class: "ui-text" }, words) : el("details", {}, el("summary", {}, "渡る値"), el("pre", {}, JSON.stringify(given, null, 1).slice(0, 2000))));
} });

function start({ draw, reads, scene, fill, own, theme }) {
  view?.stop();
  if (theme) document.documentElement.dataset.theme = theme; else delete document.documentElement.dataset.theme;
  const maker = sampleMaker({ declarations: draw.declarations, shapes: draw.shapes, reads }), here = draw.declarations.find((one) => one.kind === "scene" && one.name === scene.name);
  const names = (level) => Object.entries(draw.operations.operations).filter(([, one]) => one.level === level).map(([name]) => name);
  const hello = { reads: names("read"), writes: names("write"), humans: names("human") };
  const state = scene.menu ? {} : maker.state(here), address = `#${scene.name}?${new URLSearchParams(state)}`;
  history.replaceState(null, "", address);
  const link = ({ onData, onState }) => {
    let wanted = [];
    const given = new Set();
    const sync = async () => {
      await null;
      for (const one of wanted) {
        if (given.has(one.key)) continue;
        given.add(one.key);
        if (fill === "failed") onData(one.key, null, { error: "unreachable_sample" });
        else onData(one.key, maker.answer(one.op, fill));
      }
      onState(fill === "failed" ? { state: "waiting", error: "unreachable", hello } : { state: "live", at: Date.now(), hello });
    };
    return { want(next) { wanted = next; }, sync, start: sync, stop() {}, async act(op, input) { tell({ kind: "act", op, input }); return draw.shapes[op] ? maker.answer(op, "normal") : {}; } };
  };
  document.getElementById("root").replaceChildren();
  const declarations = structuredClone(draw.declarations), app = declarations.find((one) => one.kind === "app");
  app.words = { ...app.words, errors: { unreachable_sample: "サービスに届かない時の見え方です。", ...app.words?.errors } };
  view = openUi({ root: document.getElementById("root"), declarations, operations: draw.operations, own, home: "https://example.com", draws: standIn, link });
}

addEventListener("message", (event) => { if (event.source === parent && event.data?.kind === "draw") start(event.data); });
// 別のシーンへ移る操作は、親の画面に任せる。同じシーンの中の値の変化は、そのまま通す
addEventListener("hashchange", (event) => {
  const was = new URL(event.oldURL).hash.slice(1).split("?")[0], now = location.hash.slice(1).split("?")[0];
  if (was === now) return;
  event.stopImmediatePropagation();
  history.back();
  tell({ kind: "go", to: now });
});
// 外への道は開かない
addEventListener("click", (event) => { const to = event.target.closest?.("a[href]"); if (to && !to.getAttribute("href").startsWith("#")) { event.preventDefault(); tell({ kind: "act", op: "開く", input: { to: to.getAttribute("href") } }); } }, true);
new ResizeObserver(() => tell({ kind: "height", height: document.getElementById("root").getBoundingClientRect().height })).observe(document.getElementById("root"));
tell({ kind: "ready" });
