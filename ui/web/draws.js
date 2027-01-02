// Domain: declared-frontend
// 宣言で書けない見せ方 (custom の draw)。決まり: 通信しない、値は文字として置く、色は screen.css と pf.css の変数だけ。
"use strict";

const svgEl = (name, more, ...inside) => {
  const out = document.createElementNS("http://www.w3.org/2000/svg", name);
  for (const [key, one] of Object.entries(more)) if (one !== undefined && one !== false) out.setAttribute(key, one);
  out.append(...inside.flat(9).filter((one) => one !== undefined && one !== null && one !== false));
  return out;
};
const signed = (one) => (one > 0 ? `+${one}` : one < 0 ? `−${-one}` : "0");

// 感情曲線。横に場面の順、縦に感情の値 (−5 から 5)。点を選ぶと、その場面の言葉を下に出す
function drawEmotionCurve({ stages, drop }, { el }) {
  const list = Array.isArray(stages) ? stages : [], step = matchMedia("(max-width: 767px)").matches ? 92 : Math.max(104, Math.min(170, 980 / Math.max(list.length, 1)));
  const L = 64, R = 24, T = 40, H = 220, W = L + step * list.length + R, BOTTOM = T + H;
  const x = (i) => L + step * (i + 0.5), y = (one) => T + ((5 - one) / 10) * H;
  const path = (points) => points.map(([a, b], i) => `${i ? "L" : "M"}${a.toFixed(1)} ${b.toFixed(1)}`).join("");
  const seen = list.map((one, i) => [one, i]).filter(([one]) => typeof one.observed === "number");
  const said = el("p", { class: "pf-said", role: "status" }, "点を押すと、その場面の言葉が出ます。");
  const tell = (one) => { said.replaceChildren(el("b", {}, `${one.ordinal}. ${one.name}`), ` ねらい ${signed(one.valence)}${one.emotion ? ` ${one.emotion}` : ""}${typeof one.observed === "number" ? `、実測 ${signed(one.observed)}` : ""}${one.cause ? `。${one.cause}` : ""}`); };
  const phases = [];
  for (const [i, one] of list.entries()) { if (one.phase && phases.at(-1)?.name === one.phase) phases.at(-1).to = i; else phases.push({ name: one.phase, from: i, to: i }); }
  const fits = (words, size) => { const all = [...String(words ?? "")], most = Math.floor(size / 13); return all.length > most ? all.slice(0, most - 1).join("") + "…" : all.join(""); };
  const twoLines = (words, size) => { const all = [...words], most = Math.floor(size / 13); return all.length > most ? [all.slice(0, most).join(""), fits(all.slice(most).join(""), size)] : [words]; };
  const fell = drop ? list.findIndex((one, i) => i > 0 && one.name === drop.to && list[i - 1].name === drop.from) : -1;
  const point = (one, i, value, kind) => svgEl("g", { class: `pf-dot pf-${kind}`, ...(kind === "aim" ? { tabindex: "0", role: "button", "aria-label": `${one.ordinal}. ${one.name}、ねらい ${signed(one.valence)} ${one.emotion ?? ""}` } : {}) },
    svgEl("circle", { class: "pf-hit", cx: x(i), cy: y(value), r: 22 }), svgEl("circle", { cx: x(i), cy: y(value), r: kind === "aim" ? 6 : 5 }));
  const aims = list.map((one, i) => { const dot = point(one, i, one.valence, "aim"); for (const name of ["pointerenter", "focus", "click"]) dot.addEventListener(name, () => tell(one)); dot.addEventListener("keydown", (event) => { if (event.key === "Enter" || event.key === " ") { event.preventDefault(); tell(one); } }); return dot; });
  const chart = svgEl("svg", { viewBox: `0 0 ${W} ${BOTTOM + 68}`, width: W, height: BOTTOM + 68, role: "group", "aria-label": `感情曲線。場面 ${list.length} 個` },
    phases.filter((one) => one.name).map((one) => [svgEl("line", { class: "pf-phase", x1: L + step * one.from + 6, x2: L + step * (one.to + 1) - 6, y1: 26, y2: 26 }), svgEl("text", { x: L + step * (one.from + one.to + 1) / 2, y: 17, "text-anchor": "middle" }, fits(one.name, step * (one.to - one.from + 1)))]),
    [5, 0, -5].map((one) => [svgEl("line", { class: one ? "pf-grid" : "pf-zero", x1: L, x2: W - R, y1: y(one), y2: y(one) }), svgEl("text", { class: "pf-soft", x: L - 8, y: y(one) + 4, "text-anchor": "end" }, { 5: "うれしい", 0: "ふつう", "-5": "つらい" }[one])]),
    fell > 0 && svgEl("rect", { class: "pf-drop", x: x(fell - 1), y: T, width: step, height: H }),
    svgEl("path", { class: "pf-line pf-aim", d: path(list.map((one, i) => [x(i), y(one.valence)])) }),
    seen.length > 1 && svgEl("path", { class: "pf-line pf-seen", d: path(seen.map(([one, i]) => [x(i), y(one.observed)])) }),
    seen.map(([one, i]) => point(one, i, one.observed, "seen")), aims,
    list.map((one, i) => [twoLines(`${one.ordinal}. ${one.name}`, step - 8).map((line, n) => svgEl("text", { x: x(i), y: BOTTOM + 20 + n * 17, "text-anchor": "middle" }, line)), svgEl("text", { class: "pf-soft", x: x(i), y: BOTTOM + 58, "text-anchor": "middle" }, fits(one.emotion, step - 8))]));
  return el("figure", { class: "pf-curve" },
    seen.length > 0 && el("ul", { class: "pf-keys" }, el("li", {}, el("span", { class: "pf-key pf-aim" }), "ねらい"), el("li", {}, el("span", { class: "pf-key pf-seen" }), "遊んだ人の実測"), fell > 0 && el("li", {}, el("span", { class: "pf-key pf-drop" }), "いちばん下がる所")),
    el("div", { class: "pf-scroll", tabindex: "0", role: "region", "aria-label": "感情曲線" }, chart), said);
}

// シーンを、見本のデータで描いた枠。描くのは preview.html の中だけで、ここは枠と切り替えを持つ
const previewChoice = { size: matchMedia("(max-width: 767px)").matches ? "phone" : "pc", fill: "normal", view: "own" };
function drawScenePreview({ draw, reads, scene, service }, { el }) {
  const SIZES = { phone: ["スマホの幅", 390], pc: ["PC の幅", 1100] };
  const frame = el("iframe", { src: "preview.html", title: `「${scene.title}」を見本のデータで描いた物` }), stage = el("div", { class: "pf-stage" }, frame);
  const log = el("ol", { class: "pf-log" }), note = el("p", { class: "pf-said", role: "status" }, "ボタンを押しても、どこにも届きません。呼ぶ操作と渡す値が、ここに出ます。");
  let tall = 480, count = 0;
  const fit = () => {
    const wide = SIZES[previewChoice.size][1], room = stage.clientWidth || wide, scale = Math.min(1, room / wide);
    frame.style.cssText = `width:${wide}px;height:${tall}px;transform:scale(${scale})`;
    stage.style.height = `${Math.ceil(tall * scale)}px`;
  };
  const show = () => { fit(); frame.contentWindow?.postMessage({ kind: "draw", draw, reads, scene, fill: previewChoice.fill, own: previewChoice.view === "own", theme: document.documentElement.dataset.theme ?? "" }, "*"); };
  const choice = (name, label, options) => {
    const buttons = options.map(([key, words]) => el("button", { type: "button", class: "ui-button", "aria-pressed": String(previewChoice[name] === key), onclick: () => { previewChoice[name] = key; for (const [i, [each]] of options.entries()) buttons[i].setAttribute("aria-pressed", String(each === key)); show(); } }, words));
    return el("div", { class: "pf-choice", role: "group", "aria-label": label }, el("span", { class: "ui-soft" }, label), el("div", { class: "ui-filter" }, buttons));
  };
  const hear = (event) => {
    if (event.source !== frame.contentWindow) { if (!frame.isConnected && count > 0) removeEventListener("message", hear); return; }
    const told = event.data;
    count += 1;
    if (told?.kind === "ready") show();
    if (told?.kind === "height" && Number.isFinite(told.height)) { tall = Math.min(6000, Math.max(240, Math.ceil(told.height))); fit(); }
    if (told?.kind === "act") { note.textContent = "呼ばれた操作 (新しい順)。見本なので、どこにも届いていません。"; log.prepend(el("li", {}, el("code", {}, String(told.op)), " ", el("code", {}, JSON.stringify(told.input ?? {})))); while (log.children.length > 8) log.lastChild.remove(); }
    if (told?.kind === "go") location.hash = `#scene?${new URLSearchParams({ repo: service.repo ?? "", app: service.app ?? "", ref: service.ref ?? "", name: String(told.to) })}`;
  };
  addEventListener("message", hear);
  new ResizeObserver(fit).observe(stage);
  new MutationObserver(() => { if (frame.isConnected) show(); }).observe(document.documentElement, { attributes: true, attributeFilter: ["data-theme"] });
  return el("section", { class: "pf-preview" }, el("h2", {}, "見え方 (中身は見本です)"),
    el("div", { class: "pf-tools" }, choice("size", "幅", Object.entries(SIZES).map(([key, [words]]) => [key, words])), choice("fill", "中身", [["normal", "ふつう"], ["empty", "空"], ["failed", "読めない"], ["long", "長い文"]]), choice("view", "見方", [["own", "サービスの画面"], ["mine", "個人の画面"]])),
    draw.planned?.length > 0 && el("p", { class: "ui-soft" }, `まだ口の無い操作 ${draw.planned.length} 件も、ある物として描いています。`), stage, note, log);
}

const PF_DRAWS = { "emotion-curve": drawEmotionCurve, "scene-preview": drawScenePreview };
