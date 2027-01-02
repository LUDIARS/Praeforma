// Domain: declared-frontend
// 本物の praeforma-native と本物の Chrome で、全部の画面を開いて操作する。CI の native.yml が回す。
//   node ui/tests/browser.mjs --native <praeforma-native> --chrome <chrome> --out <フォルダ> [--pg-bindir <dir>]
// PC (1280) とスマホ (390) の幅、明るい配色と暗い配色で見る。画面の写しを --out に残す。データは見本だけ。
import assert from "node:assert/strict";
import { execFileSync, spawn } from "node:child_process";
import { mkdirSync, mkdtempSync, readdirSync, rmSync, cpSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { freePort, repoRoot, start, startPostgres, waitHealthy } from "../../native/tests/parity/lib.mjs";
import { door, makeSample } from "./sample.mjs";
import { shopFiles } from "./service/make.mjs";

const { values } = parseArgs({ options: { native: { type: "string" }, chrome: { type: "string" }, out: { type: "string" }, "pg-bindir": { type: "string" } } });
assert.ok(values.native && values.chrome && values.out, "--native と --chrome と --out を渡す");
const native = resolve(values.native), out = resolve(values.out), work = mkdtempSync(join(tmpdir(), "pf-ui-browser-")), rest = (ms) => new Promise((done) => setTimeout(done, ms));
mkdirSync(out, { recursive: true });

// 見るリポ 2 つ: わざと欠けを入れた見本の店と、Praeforma 自身の画面
function repo(name, fill) {
  const dir = join(work, "repos", name), git = (...args) => execFileSync("git", ["-C", dir, "-c", "user.name=sample", "-c", "user.email=sample@example.com", ...args], { stdio: "pipe" });
  mkdirSync(dir, { recursive: true });
  fill(dir);
  git("init", "-q", "-b", "main"); git("add", "-A"); git("commit", "-q", "-m", "見本の宣言");
}
repo("shop", (dir) => { for (const [path, text] of Object.entries(shopFiles())) { mkdirSync(join(dir, dirname(path)), { recursive: true }); writeFileSync(join(dir, path), text); } });
repo("praeforma", (dir) => { for (const from of ["ui/screens", "ui/interface", "spec/feature"]) cpSync(join(repoRoot, from), join(dir, from), { recursive: true }); });

// ---- Chrome を CDP で動かす ----
const chrome = spawn(values.chrome, ["--headless=new", "--remote-debugging-port=0", `--user-data-dir=${join(work, "profile")}`, "--no-first-run", "--no-default-browser-check", "--disable-gpu", "--hide-scrollbars", "--lang=ja", "about:blank"], { stdio: ["ignore", "ignore", "pipe"] });
const address = await new Promise((done, fail) => { let said = ""; const late = setTimeout(() => fail(new Error(`Chrome が起動しない: ${said}`)), 30_000); chrome.stderr.on("data", (text) => { said += text; const found = /DevTools listening on (ws:\S+)/.exec(said); if (found) { clearTimeout(late); done(found[1]); } }); });
const socket = new WebSocket(address), waits = new Map(), faults = [];
let count = 0, session;
await new Promise((done, fail) => { socket.onopen = done; socket.onerror = fail; });
socket.onmessage = ({ data }) => {
  const told = JSON.parse(data), wait = waits.get(told.id);
  if (wait) { waits.delete(told.id); if (told.error) wait.fail(new Error(told.error.message)); else wait.done(told.result); }
  if (told.method === "Runtime.exceptionThrown") faults.push(told.params.exceptionDetails.exception?.description ?? told.params.exceptionDetails.text);
  if (told.method === "Log.entryAdded" && told.params.entry.level === "error" && !/favicon/.test(told.params.entry.url ?? "")) faults.push(`${told.params.entry.text} ${told.params.entry.url ?? ""}`);
};
const send = (method, params = {}) => new Promise((done, fail) => { const id = ++count; waits.set(id, { done, fail }); socket.send(JSON.stringify({ id, method, params, ...(session ? { sessionId: session } : {}) })); });
const { targetId } = await send("Target.createTarget", { url: "about:blank" });
({ sessionId: session } = await send("Target.attachToTarget", { targetId, flatten: true }));
for (const domain of ["Page", "Runtime", "Log"]) await send(`${domain}.enable`);
const run = async (code) => { const told = await send("Runtime.evaluate", { expression: `(async () => { ${code} })()`, awaitPromise: true, returnByValue: true }); if (told.exceptionDetails) throw new Error(told.exceptionDetails.exception?.description ?? told.exceptionDetails.text); return told.result.value; };
const wide = (on) => send("Emulation.setDeviceMetricsOverride", { width: on ? 1280 : 390, height: on ? 900 : 844, deviceScaleFactor: 1, mobile: !on });
const dark = (on) => run(`document.documentElement.dataset.theme = "${on ? "dark" : "light"}"`);
async function settle() {
  let before = "";
  for (const end = Date.now() + 15_000; Date.now() < end; await rest(120)) {
    const text = await run(`const frame = document.querySelector("iframe")?.contentDocument?.getElementById("root"); return document.getElementById("root")?.innerText + "\\n----\\n" + (document.querySelector("iframe") ? frame?.innerText || "読んでいます。" : "");`).catch(() => "");
    if (/に確かめました/.test(text) && !/読んでいます。|つないでいます/.test(text) && text === before) return text;
    before = text;
  }
  throw new Error(`開ききらない: ${before.slice(0, 400)}`);
}
async function picture(name) {
  const { cssContentSize } = await send("Page.getLayoutMetrics");
  const { data } = await send("Page.captureScreenshot", { format: "png", captureBeyondViewport: true, clip: { x: 0, y: 0, width: cssContentSize.width, height: Math.min(cssContentSize.height, 5000), scale: 1 } });
  writeFileSync(join(out, `${name}.png`), Buffer.from(data, "base64"));
}
// 横のはみ出し、小さすぎる押す所、埋もれた文字。枠の中のシーンも同じに見る
const LOOK = `
  const found = [], short = (one) => (one.textContent || one.name || one.tagName).trim().slice(0, 24);
  for (const page of [document, document.querySelector("iframe")?.contentDocument].filter(Boolean)) {
    const root = page.documentElement, view = page.defaultView, pen = document.createElement("canvas").getContext("2d", { willReadFrequently: true });
    if (root.scrollWidth > root.clientWidth + 1) found.push("横にはみ出す: " + ([...page.querySelectorAll("main *")].filter((one) => one.getBoundingClientRect().right > root.clientWidth + 1 && !one.closest(".ui-scroll, .pf-scroll, .pf-stage")).map(short)[0] ?? ""));
    const seen = (one) => one.checkVisibility() && one.getBoundingClientRect().height > 0;
    for (const one of page.querySelectorAll("button, select, summary, textarea, input:not([type=checkbox])")) if (seen(one) && one.getBoundingClientRect().height < 32) found.push("低すぎる: " + short(one));
    const rgba = (color) => { pen.clearRect(0, 0, 1, 1); pen.fillStyle = color; pen.fillRect(0, 0, 1, 1); return pen.getImageData(0, 0, 1, 1).data; };
    const light = (color) => [0.2126, 0.7152, 0.0722].reduce((sum, weight, i) => { const part = color[i] / 255; return sum + weight * (part <= 0.04045 ? part / 12.92 : ((part + 0.055) / 1.055) ** 2.4); }, 0);
    for (const one of page.querySelectorAll("#root *")) {
      if (one.closest("svg, iframe, :disabled") || !seen(one) || ![...one.childNodes].some((each) => each.nodeType === 3 && each.data.trim())) continue;
      let under = one, back = [0, 0, 0, 0];
      while (under && back[3] < 255) { back = rgba(view.getComputedStyle(under).backgroundColor); under = under.parentElement; }
      const [a, b] = [light(rgba(view.getComputedStyle(one).color)), light(back)].sort((x, y) => y - x);
      if (back[3] === 255 && (a + 0.05) / (b + 0.05) < 4.5) found.push("文字が薄い: " + short(one));
    }
  }
  return [...new Set(found)].slice(0, 6);`;

const wrong = [];
let server, pg, turn = 0;
try {
  pg = await startPostgres(join(work, "pg"), values["pg-bindir"]);
  const port = await freePort(), base = `http://localhost:${port}`;
  const env = { PRAEFORMA_DATABASE_URL: pg.url, PRAEFORMA_LOCAL_MODE: "1", PRAEFORMA_LOCAL_STORAGE: "postgres", PRAEFORMA_PORT: String(port), PRAEFORMA_REPO_ROOT: repoRoot, PRAEFORMA_GIT_REPOS_ROOT: join(work, "repos") };
  execFileSync(native, ["migrate"], { env: { ...process.env, ...env }, stdio: "pipe" });
  server = start("native", native, [], env);
  await waitHealthy(port, server, "praeforma-native");
  const project = await makeSample(base), { read } = door(base), specs = (await read("specs.list", { project })).specs, rules = (await read("principles.list", { project })).principles;

  async function open(name, hash, must = []) {
    faults.length = 0;
    await wide(true);
    await send("Page.navigate", { url: `${base}/ui/?${++turn}#${hash}` });
    const say = (what) => wrong.push(`${name}: ${what}`);
    let text;
    try { text = await settle(); } catch (error) { say(error.message); await picture(`${name}-失敗`); return ""; }
    if (/読めません|直す所があります|描く物がありません/.test(text)) say(`読めない物がある: ${/.*(読めません|直す所があります|描く物がありません).*/.exec(text)[0]}`);
    if (/undefined|NaN|\[object|Invalid Date/.test(text)) say(`値の入らなかった跡: ${/.{0,30}(undefined|NaN|\[object|Invalid Date).{0,30}/.exec(text)[0]}`);
    for (const one of must) if (!text.includes(one)) say(`「${one}」が出ない`);
    for (const [size, on] of [["PC", true], ["スマホ", false]]) {
      await wide(on); await rest(250);
      for (const theme of ["light", "dark"]) { await dark(theme === "dark"); await rest(200); await settle(); for (const one of await run(LOOK)) say(`${size} ${theme}: ${one}`); if (theme === "light" || !on) await picture(`${name}-${size}${theme === "dark" ? "-暗い" : ""}`); }
    }
    for (const one of faults) say(`誤り: ${one.slice(0, 300)}`);
    return text;
  }
  const press = async (words, from = "document") => { assert.ok(await run(`const one = [...${from}.querySelectorAll("button, summary, a")].find((each) => each.checkVisibility() && each.textContent.trim() === ${JSON.stringify(words)}); one?.click(); return Boolean(one);`), `「${words}」が見つからない`); await rest(300); return settle(); };
  const type = (label, text) => run(`const field = [...document.querySelectorAll("details[open] label.ui-field")].filter((one) => one.checkVisibility() && one.firstChild.textContent === ${JSON.stringify(label)}).at(-1), input = field.querySelector("input, textarea, select"); input.value = ${JSON.stringify(text)}; input.dispatchEvent(new Event(input.tagName === "SELECT" ? "change" : "input", { bubbles: true }));`);

  const spec = (code) => specs.find((one) => one.code === code).id, rule = (code) => rules.find((one) => one.code === code).id;
  await open("1-UX", "ux", ["感情曲線", "いちばん低い所", "原則 P1 決めた訳まで戻れる"]);
  await open("2-原則", `principle?project=${project}&id=${rule("P1")}`, ["根拠の場面", "SPEC-01"]);
  await open("3-仕様", "specs", ["原則と食い違う", "見直しが要る"]);
  await open("4-断片", "specs?kind=fragment", ["まだ体系に入れていない", "実測も入れたい"]);
  await open("5-仕様の詳細", `spec?project=${project}&id=${spec("SPEC-01")}`, ["この仕様の決まり", "体験: 1. 決めたことを探す"]);
  await open("6-シーン", "scenes", ["shop: 見本の店", "直す所 1", "praeforma: Praeforma"]);
  await open("7-サービスのシーン", "service?repo=shop&app=shop", ["売り上げ", "直す所がある", "まだ無い操作を使う"]);
  await open("8-シーンの確認", "scene?repo=shop&app=shop&name=orders", ["見え方 (中身は見本です)", "パーツ、操作、行き先の欠けは見つかりませんでした。", "見本の項目その 1", "仕様がシーンを名指し"]);
  await open("9-欠けのあるシーン", "scene?repo=shop&app=shop&name=sales", ["必須パーツ sales-chart がありません", "答えに無い欄 total"]);
  await open("10-Pf自身のシーン", "scene?repo=praeforma&app=praeforma&name=specs", ["仕様", "見本"]);

  // ---- 操作 ----
  await wide(true);
  await send("Page.navigate", { url: `${base}/ui/?steps#ux` }); await settle();
  await press("場面を足す"); await type("場面の名前", "人に見せる"); await type("感じること", "誇らしい"); await type("感情のねらい", "5");
  assert.match(await press("足す"), /8\. 人に見せる/, "足した場面が出ない");
  await send("Page.navigate", { url: `${base}/ui/?rule#principle?project=${project}&id=${rule("P4")}` }); await settle();
  await press("採用する");
  assert.match(await press("採用する"), /に採用/, "採用した印が出ない");
  await send("Page.navigate", { url: `${base}/ui/?spec#spec?project=${project}&id=${spec("SPEC-06")}` }); await settle();
  await press("原則を付ける"); await type("原則", rule("P4"));
  assert.match(await press("決める"), /P4 変わった所だけを知らせる/, "付けた原則が出ない");
  // 枠の中のボタンは、呼ぶ操作だけを見せて、どこにも送らない
  const frame = `document.querySelector("iframe").contentDocument`;
  await send("Page.navigate", { url: `${base}/ui/?frame#scene?repo=shop&app=shop&name=order` }); await settle();
  await press("送ったことにする", frame);
  assert.match(await press("送ったことにする", frame), /orders\.send \{"id":"mihon-1"\}/, "呼ぶ操作が出ない");
  await press("空"); await press("読めない"); assert.match(await settle(), /読めません/, "読めない時の見え方にならない");
  await press("ふつう");
  assert.match(await press("注文へ戻る", frame), /注文を届ける順に見る/, "枠の中の道で、行き先のシーンへ移らない");
  assert.equal(await run(`return new URLSearchParams(location.hash.split("?")[1]).get("name")`), "orders");
} catch (error) { wrong.push(error.stack); await picture("止まった所").catch(() => {}); } finally {
  server?.kill(); chrome.kill();
  await rest(500);
  pg?.stop();
  rmSync(work, { recursive: true, force: true, maxRetries: 5 });
}
for (const one of wrong) console.log(`直す: ${one}`);
console.log(`画面の写し ${readdirSync(out).length} 枚、直す所 ${wrong.length}`);
process.exit(wrong.length ? 1 : 0);
