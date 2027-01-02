#!/usr/bin/env node
// Domain: declared-frontend
// 動いている Praeforma から、読むだけの写しを 1 つのフォルダに書き出す。claude.ai の Artifact のように、サーバを持てない所へ置くため。
//   node ui/tools/export.mjs --url http://localhost:8889 --out <フォルダ> [--project <id>] [--services concordia,actio] [--title <題名>] [--note <帯に出す文>]
// 書き出すのは、選んだプロジェクト 1 つ (既定は最後に動いた物) の UX と仕様と、選んだサービス (既定は全部) のシーン。出す先を人に見せる時は、中身を先に確かめる。
import { cpSync, existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";
import { door } from "../tests/sample.mjs";

const { values } = parseArgs({ options: { url: { type: "string", default: "http://localhost:8889" }, out: { type: "string" }, project: { type: "string" }, services: { type: "string" }, title: { type: "string", default: "Praeforma" }, note: { type: "string", default: "" } } });
if (!values.out) { console.error("使い方: node ui/tools/export.mjs --url <Praeforma> --out <フォルダ> [--project <id>] [--services <リポ,…>] [--title <題名>] [--note <文>]"); process.exit(2); }
if (existsSync(values.out) && readdirSync(values.out).length) { console.error("出す先のフォルダが空ではありません"); process.exit(2); }

const WEB = fileURLToPath(new URL("../web/", import.meta.url)), { read } = door(values.url), files = {};
mkdirSync(join(values.out, "data"), { recursive: true });
const put = (name, data) => writeFileSync(join(values.out, name), JSON.stringify(data));
// 細かい答えは 12 個ずつ 1 つのファイルにまとめる (置ける数に限りのある所のため)。同じ答えに、いくつの頼み方があっても置くのは 1 つ
const PACK = 12, packs = new Map();
function packed(group, name, data) { const pack = packs.get(group) ?? { number: 1, all: {} }; packs.set(group, pack); if (Object.keys(pack.all).length >= PACK) { pack.number += 1; pack.all = {}; } pack.all[name] = data; const file = `data/${group}-${pack.number}.json`; put(file, pack.all); return `${file}#${name}`; }
const keep = (name, data, ...asks) => { const file = Array.isArray(name) ? packed(...name, data) : `data/${name}.json`; if (!Array.isArray(name)) put(file, data); for (const [op, input] of asks) files[op + " " + JSON.stringify(Object.fromEntries(Object.entries(input).sort(([a], [b]) => (a < b ? -1 : 1))))] = file; };

// 企画。写しでは書けないので、書く所は閉じておく
const projects = (await read("projects.list")).projects, project = values.project ? projects.find((one) => one.id === values.project) : projects[0];
if (values.project && !project) throw new Error("プロジェクトが見つかりません");
keep("projects", { projects: project ? [project] : [] }, ["projects.list", {}]);
if (project) {
  const both = (op, more = {}) => [[op, { project: project.id, ...more }], [op, more]];
  for (const op of ["ux.show", "principles.list", "specs.list", "fragments.list"]) { const data = await read(op, { project: project.id }); if ("can_edit" in data) data.can_edit = false; keep(op, data, ...both(op)); }
  for (const { id } of (await read("specs.list", { project: project.id })).specs) keep(["spec", id], { ...(await read("specs.show", { project: project.id, id })), can_edit: false }, ...both("specs.show", { id }));
}

// シーン。写しに入れた枝だけを、選べる枝にする
const wanted = values.services?.split(","), { services, unread } = await read("scenes.services"), chosen = services.filter((one) => !wanted || wanted.includes(one.repo));
const only = (one) => ({ ...one, refs: [one.ref] });
keep("services", { services: chosen.map(only), unread: wanted ? [] : unread }, ["scenes.services", {}]);
let scenes = 0;
for (const { repo, app, ref } of chosen) {
  const ways = [{ repo }, { repo, app }, { repo, app, ref }, { repo, ref }], list = await read("scenes.list", { repo, app });
  keep(`scenes-${repo}-${app}`, { ...list, service: only(list.service) }, ...ways.map((one) => ["scenes.list", one]));
  for (const { name } of list.scenes) { const one = await read("scenes.show", { repo, app, scene: name }); keep([`scene-${repo}-${app}`, name], { ...one, service: only(one.service) }, ...ways.map((way) => ["scenes.show", { ...way, scene: name }])); scenes += 1; }
}

for (const name of ["preview.html", "screen.css", "pf.css", "declaration.js", "screen.js", "front.js", "draws.js", "samples.js", "preview.js", "copy.js", "page.js"]) cpSync(join(WEB, name), join(values.out, name));
const plain = (text) => text.replace(/[&<>"]/g, (one) => `&#${one.charCodeAt(0)};`);
writeFileSync(join(values.out, "index.html"), readFileSync(join(WEB, "index.html"), "utf8").replace("<title>Praeforma</title>", `<title>${plain(values.title)}</title>\n<meta name="claude:search" content="Praeforma の UX、仕様、シーンの画面。各サービスのシーンを見本の中身で開いて確かめる">`)
  .replace('<div id="bar" class="ui-sample pf-bar"><a href="/">今までの画面へ</a></div>', '<div id="bar" class="ui-sample pf-bar"></div>').replace('<script src="page.js">', '<script src="copy.js"></script>\n<script src="page.js">'));
for (const name of ["declarations.json", "operations.json"]) put(name, await (await fetch(`${values.url}/ui/${name}`)).json());
const reads = Object.entries(JSON.parse(readFileSync(join(values.out, "operations.json"), "utf8")).operations).filter(([, one]) => one.level === "read").map(([name]) => name);
put("copy.json", { at: new Date().toISOString(), note: values.note, reads, files });
console.log(`${values.out}: ファイル ${readdirSync(values.out).length + readdirSync(join(values.out, "data")).length - 1}、シーン ${scenes}、サービス ${chosen.map((one) => `${one.repo} ${one.short}`).join("、")}`);
