// Domain: declared-frontend
// 本物の praeforma-native と本物の Chrome で、全部の画面を開いて操作する。CI の native.yml が回す。
//   node ui/tests/browser.mjs --native <praeforma-native> --chrome <chrome> --out <フォルダ> [--pg-bindir <dir>]
// 読むだけの写し (ui/tools/export.mjs) も同じに開く。PC (1280) とスマホ (390) の幅、明るい配色と暗い配色で見る。画面の写しを --out に残す。データは見本だけ。
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { cpSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import http from "node:http";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { freePort, repoRoot, start, startPostgres, waitHealthy } from "../../native/tests/parity/lib.mjs";
import { openChrome, rest } from "./chrome.mjs";
import { door, makeSample } from "./sample.mjs";
import { shopFiles } from "./service/make.mjs";

const { values } = parseArgs({ options: { native: { type: "string" }, chrome: { type: "string" }, out: { type: "string" }, "pg-bindir": { type: "string" } } });
assert.ok(values.native && values.chrome && values.out, "--native と --chrome と --out を渡す");
const native = resolve(values.native), out = resolve(values.out), work = mkdtempSync(join(tmpdir(), "pf-ui-browser-"));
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

const page = await openChrome(values.chrome, out), { run, wide, settle, picture } = page;
const wrong = [];
let server, pg, files, turn = 0;
try {
  pg = await startPostgres(join(work, "pg"), values["pg-bindir"]);
  const port = await freePort(), base = `http://localhost:${port}`;
  const env = { PRAEFORMA_DATABASE_URL: pg.url, PRAEFORMA_LOCAL_MODE: "1", PRAEFORMA_LOCAL_STORAGE: "postgres", PRAEFORMA_PORT: String(port), PRAEFORMA_REPO_ROOT: repoRoot, PRAEFORMA_GIT_REPOS_ROOT: join(work, "repos") };
  execFileSync(native, ["migrate"], { env: { ...process.env, ...env }, stdio: "pipe" });
  server = start("native", native, [], env);
  await waitHealthy(port, server, "praeforma-native");
  const project = await makeSample(base), { read } = door(base), specs = (await read("specs.list", { project })).specs, rules = (await read("principles.list", { project })).principles;

  const open = (name, hash, must) => page.look(name, `${base}/ui/?${++turn}#${hash}`, must, wrong, { places: true });
  const press = async (words, from = "document") => { assert.ok(await run(`const one = [...${from}.querySelectorAll("button, summary, a")].find((each) => each.checkVisibility() && each.textContent.trim() === ${JSON.stringify(words)}); one?.click(); return Boolean(one);`), `「${words}」が見つからない`); await rest(300); return settle(); };
  const type = (label, text) => run(`const field = [...document.querySelectorAll("details[open] label.ui-field")].filter((one) => one.checkVisibility() && one.firstChild.textContent === ${JSON.stringify(label)}).at(-1), input = field.querySelector("input, textarea, select"); input.value = ${JSON.stringify(text)}; input.dispatchEvent(new Event(input.tagName === "SELECT" ? "change" : "input", { bubbles: true }));`);

  const spec = (code) => specs.find((one) => one.code === code).id, rule = (code) => rules.find((one) => one.code === code).id;
  // 日本語の字形が無いと、幅の確かめが甘くなる
  await page.go(`${base}/ui/`); await settle();
  assert.ok(await run(`const pen = document.createElement("canvas").getContext("2d"); pen.font = "20px " + getComputedStyle(document.body).fontFamily; return pen.measureText("見本").width > 36;`), "日本語の字形が無い");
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
  await page.go(`${base}/ui/?steps#ux`); await settle();
  await press("場面を足す"); await type("場面の名前", "人に見せる"); await type("感じること", "誇らしい"); await type("感情のねらい", "5");
  assert.match(await press("足す"), /8\. 人に見せる/, "足した場面が出ない");
  await page.go(`${base}/ui/?rule#principle?project=${project}&id=${rule("P4")}`); await settle();
  await press("採用する");
  assert.match(await press("採用する"), /に採用/, "採用した印が出ない");
  await page.go(`${base}/ui/?spec#spec?project=${project}&id=${spec("SPEC-06")}`); await settle();
  await press("原則を付ける"); await type("原則", rule("P4"));
  assert.match(await press("決める"), /P4 変わった所だけを知らせる/, "付けた原則が出ない");
  // 枠の中のボタンは、呼ぶ操作だけを見せて、どこにも送らない
  const frame = `document.querySelector("iframe").contentDocument`;
  await page.go(`${base}/ui/?frame#scene?repo=shop&app=shop&name=order`); await settle();
  await press("送ったことにする", frame);
  assert.match(await press("送ったことにする", frame), /orders\.send \{"id":"mihon-1"\}/, "呼ぶ操作が出ない");
  await press("空"); assert.match(await press("読めない"), /切れています。自動でつなぎ直します/, "つながらない時の見え方にならない");
  await press("ふつう");
  assert.match(await press("注文へ戻る", frame), /注文を届ける順に見る/, "枠の中の道で、行き先のシーンへ移らない");
  assert.equal(await run(`return new URLSearchParams(location.hash.split("?")[1]).get("name")`), "orders");
  assert.match(await press("読めない"), /読めません: サービスに届かない時の見え方です。/, "読めない時の見え方にならない");

  // ---- 書き出した写し ---- サーバの口は無く、置いたファイルだけで同じ画面が開く
  const copy = join(work, "copy");
  execFileSync(process.execPath, [join(repoRoot, "ui/tools/export.mjs"), "--url", base, "--out", copy, "--project", project], { stdio: "pipe" });
  files = http.createServer((ask, answer) => { try { const name = new URL(ask.url, "http://x").pathname.slice(1) || "index.html"; answer.setHeader("content-type", { html: "text/html", js: "text/javascript", css: "text/css", json: "application/json" }[name.split(".").at(-1)]); answer.end(readFileSync(join(copy, name))); } catch { answer.writeHead(404).end(); } });
  const copyPort = await freePort();
  await new Promise((done) => files.listen(copyPort, "127.0.0.1", done));
  for (const [name, hash, must] of [["写し-UX", "ux", ["書き出した写しです", "感情曲線"]], ["写し-シーン", "scene?repo=shop&app=shop&name=orders", ["見本の項目その 1"]]]) { const text = await page.look(name, `http://127.0.0.1:${copyPort}/?${++turn}#${hash}`, must, wrong); if (/場面を足す/.test(text)) wrong.push(`${name}: 写しなのに書く所が出ている`); }
} catch (error) { wrong.push(error.stack); await picture("止まった所").catch(() => {}); } finally {
  server?.kill(); files?.close();
  await page.close();
  await rest(300);
  pg?.stop();
  rmSync(work, { recursive: true, force: true, maxRetries: 5 });
}
for (const one of wrong) console.log(`直す: ${one}`);
console.log(`画面の写し ${readdirSync(out).length} 枚、直す所 ${wrong.length}`);
process.exit(wrong.length ? 1 : 0);
