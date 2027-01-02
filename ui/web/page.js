// Domain: declared-frontend
// Pf の画面。宣言と操作の一覧を読み、レンダラと口をつなぐ。中身は ui/screens の宣言が決める。
// 書き出した写し (ui/tools/export.mjs) では、口の代わりに copy.js が carry を渡す。
"use strict";

// 選んだプロジェクトは、メニューで別の画面へ移っても持っていく。レンダラより先に番地へ書き足す
let chosenProject = "";
const WITH_PROJECT = new Set(["ux", "specs"]);
function carryProject() {
  const [name, given] = location.hash.slice(1).split("?"), told = new URLSearchParams(given ?? "");
  if (told.has("project")) chosenProject = told.get("project");
  else if (chosenProject && WITH_PROJECT.has(name)) { told.set("project", chosenProject); history.replaceState(null, "", `#${name}?${told}`); }
  scrollTo(0, 0);
}
addEventListener("hashchange", carryProject);
carryProject();

const copied = globalThis.PF_COPY;
const readJson = async (name) => { const answer = await fetch(name, { credentials: "same-origin" }); if (!answer.ok) throw new Error(`${name}: ${answer.status}`); return answer.json(); };
Promise.all([readJson("declarations.json"), readJson("operations.json")]).then(([declarations, operations]) => {
  const app = declarations.find((one) => one.kind === "app");
  openUi({ root: document.getElementById("root"), declarations, operations, own: true, draws: PF_DRAWS, link: linkByFront(pfFront, { contract: app.contract, carry: copied?.carry ?? carryHere("v1/") }) });
}, (error) => { document.getElementById("root").textContent = `画面を読めませんでした。(${error.message})`; });
