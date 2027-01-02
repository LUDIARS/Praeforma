// Domain: declared-frontend
// 宣言の検査と、見本の中身。   node --test ui/tests/*.test.mjs
import assert from "node:assert/strict";
import { cpSync, mkdtempSync, readdirSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import test from "node:test";
import { fileURLToPath } from "node:url";
import { runInNewContext } from "node:vm";
import { checkFolder } from "../web/check.mjs";

const UI = fileURLToPath(new URL("../", import.meta.url)), json = (path) => JSON.parse(readFileSync(join(UI, path), "utf8"));
const declarations = readdirSync(join(UI, "screens")).map((name) => json(`screens/${name}`)), { operations } = json("interface/praeforma.operations.json");
const { sampleMaker } = runInNewContext(`${readFileSync(join(UI, "web/samples.js"), "utf8")}; ({ sampleMaker })`, {});

test("書式の検査に合い、必須パーツがそろっている", () => {
  const folder = mkdtempSync(join(tmpdir(), "pf-ui-"));
  try {
    for (const from of ["screens", "interface"]) cpSync(join(UI, from), folder, { recursive: true });
    assert.deepEqual(checkFolder(folder), { wrong: [], missing: [] });
  } finally { rmSync(folder, { recursive: true, force: true }); }
});

// 形のとおりか。足りない必須の欄と、型と選べる値だけを見る
function misfit(shape, value, at = "") {
  const types = [shape.type].flat().filter(Boolean), type = value === null ? "null" : Array.isArray(value) ? "array" : Number.isInteger(value) ? "integer" : typeof value;
  if (types.length && !types.includes(type) && !(type === "integer" && types.includes("number"))) return `${at}: ${type}`;
  if (shape.enum && !shape.enum.includes(value)) return `${at}: ${value}`;
  if (type === "array") return value.map((one, i) => misfit(shape.items ?? {}, one, `${at}[${i}]`)).find(Boolean);
  if (type !== "object") return undefined;
  return (shape.required ?? []).filter((name) => !(name in value)).map((name) => `${at}.${name} が無い`)[0] ?? Object.entries(shape.properties ?? {}).filter(([name]) => name in value).map(([name, one]) => misfit(one, value[name], `${at}.${name}`)).find(Boolean);
}

test("見本の答えは、どの中身でも答えの形に合う", () => {
  const made = sampleMaker({ declarations, shapes: Object.fromEntries(Object.entries(operations).map(([name, one]) => [name, one.output])), reads: [] });
  for (const [name, one] of Object.entries(operations)) for (const fill of ["normal", "empty", "long"]) assert.equal(misfit(one.output, made.answer(name, fill)), undefined, `${name} ${fill}`);
});

test("答えの形が無い操作は、見せる欄と使い方から作る", () => {
  const part = { kind: "part", words: { state: { open: "未着手", done: "完了" } }, reads: { page: { op: "tasks.list" } }, body: [{ type: "list", from: "$reads.page.tasks", key: "id", title: "{title}", badges: [{ value: "{state|words:state}" }], lines: ["{due|date}", "{tags|join}"], body: [{ type: "text", value: "急ぎ", when: { path: "urgent", is: true } }] }] };
  const made = sampleMaker({ declarations: [part], shapes: {}, reads: [{ op: "tasks.list", fields: ["tasks", "tasks[].id", "tasks[].title", "tasks[].state", "tasks[].due", "tasks[].tags", "tasks[].urgent"].map((path) => ({ path })) }] });
  const [first, second] = made.answer("tasks.list", "normal").tasks;
  assert.deepEqual([first.id, second.id, first.state, second.state, first.urgent], ["mihon-1", "mihon-2", "open", "done", true]);
  assert.ok(Array.isArray(first.tags) && !Number.isNaN(Date.parse(first.due)));
  assert.deepEqual({ ...made.state({ state: { id: "", tab: "all" } }) }, { id: "mihon-1", tab: "all" });
  assert.equal(made.answer("tasks.list", "empty").tasks.length, 0);
});

test("見本: 何番目かで読む並びは、読んでいる所まで、数の所には数を置く", () => {
  const declarations = [{ kind: "part", name: "sent", reads: { all: { op: "files" } }, body: [{ type: "list", from: "$reads.all.files", key: "0", title: "{1}", lines: ["{3|number} / {2|number} バイト"] }] }];
  const made = sampleMaker({ declarations, shapes: { files: { type: "object", properties: { files: { type: "array", items: { type: "array", items: {} } } } } }, reads: [] }).answer("files", "normal");
  assert.equal(made.files.length, 3);
  for (const row of made.files) { assert.equal(row.length, 4); assert.equal(typeof row[1], "string"); assert.ok(Number.isFinite(row[2]) && Number.isFinite(row[3])); }
});
