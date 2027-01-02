// Domain: declared-frontend
// 確かめのための Chrome。CDP で直に動かすので、npm の部品は要らない。
//   const page = await openChrome(program, out);  await page.go(url);  await page.settle();  page.close();
import { spawn } from "node:child_process";
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

export const rest = (ms) => new Promise((done) => setTimeout(done, ms));

export async function openChrome(program, out) {
  const profile = mkdtempSync(join(tmpdir(), "pf-chrome-"));
  const chrome = spawn(program, ["--headless=new", "--remote-debugging-port=0", `--user-data-dir=${join(profile, "profile")}`, "--no-first-run", "--no-default-browser-check", "--disable-gpu", "--hide-scrollbars", "--lang=ja", "about:blank"], { stdio: ["ignore", "ignore", "pipe"] });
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
  // 開いて、読み終わるまで待ち、PC とスマホの幅、明るい配色と暗い配色で見る。見つけた事は wrong に足す
  async function look(name, url, must = [], wrong = [], { dark: both = true } = {}) {
    faults.length = 0;
    await wide(true);
    await go(url);
    const say = (what) => wrong.push(`${name}: ${what}`);
    let text;
    try { text = await settle(); } catch (error) { say(error.message); await picture(`${name}-失敗`); return ""; }
    if (/読めません|直す所があります|描く物がありません/.test(text)) say(`読めない物がある: ${/.*(読めません|直す所があります|描く物がありません).*/.exec(text)[0]}`);
    if (/undefined|NaN|\[object|Invalid Date/.test(text)) say(`値の入らなかった跡: ${/.{0,30}(undefined|NaN|\[object|Invalid Date).{0,30}/.exec(text)[0]}`);
    for (const one of must) if (!text.includes(one)) say(`「${one}」が出ない`);
    for (const [size, on] of [["PC", true], ["スマホ", false]]) {
      await wide(on); await rest(250);
      for (const theme of both ? ["light", "dark"] : ["light"]) { await dark(theme === "dark"); await rest(200); await settle(); for (const one of await run(LOOK)) say(`${size} ${theme}: ${one}`); if (theme === "light" || !on) await picture(`${name}-${size}${theme === "dark" ? "-暗い" : ""}`); }
    }
    for (const one of faults) say(`誤り: ${one.slice(0, 300)}`);
    return text;
  }
  const go = (url) => send("Page.navigate", { url });
  return { run, wide, dark, go, settle, picture, look, async close() { chrome.kill(); await rest(500); rmSync(profile, { recursive: true, force: true, maxRetries: 5 }); } };
}
