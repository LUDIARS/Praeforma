// native/tests/fixtures/05-studio.json を Node 版の実装 (server/src/lib/anatomia-graph/ と server/src/lib/llm.ts) から作る。
//   (cd server && node --import tsx ../native/tools/gen-05-studio-fixtures.mjs > ../native/tests/fixtures/05-studio.json)
// C++ の pf/areas/a05_studio が同じ入力で同じ結果を出すことを ctest で確かめる。Anatomia は fetch の代役、claude は使い捨ての偽 CLI。
import { createHash } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = process.env.PF_REPO_ROOT ? resolve(process.env.PF_REPO_ROOT) : resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const load = (path) => import(pathToFileURL(join(root, path)).href);
const { fetchStudioGraph } = await load('server/src/lib/anatomia-graph/client.ts');
const { suggestRequirements, ingestDocuments } = await load('server/src/lib/llm.ts');
const { AppError } = await load('server/src/lib/errors.ts');

const outcome = async (run) => {
  try {
    return { result: await run() };
  } catch (e) {
    if (e instanceof AppError) return { error: { ...e.toJSON(), status: e.status } };
    if (e instanceof TypeError) return { error: { error: 'internal_error', status: 500 } };
    throw e;
  }
};

// ── 語の分け方 ── 文字の種類の表と、V8 の Unicode の版。C++ の ICU が古い・新しいときの差を見分けるために版も持つ
const ranges = [];
for (let cp = 0; cp <= 0x10ffff; cp += 1) {
  if (cp >= 0xd800 && cp <= 0xdfff) continue;
  if (!/[\p{L}\p{N}_]/u.test(String.fromCodePoint(cp))) continue;
  const last = ranges.at(-1);
  if (last && last[1] === cp - 1) last[1] = cp;
  else ranges.push([cp, cp]);
}

// ── グラフ ── 上流の本文 (文字列) から選んだ結果まで
const node = (id, name, path, kind = 'function') => ({ id, name, kind, ...(path === undefined ? {} : { sourceRange: { filePath: path } }) });
const edge = (from, to, kind = 'calls') => ({ from, to, kind });
const basic = {
  nodes: [node('b', 'Battle_start', 'src/battle.ts'), node('a', 'battle_start', 'src/battle.ts'), node('f', 'src/battle.ts', 'src/battle.ts', 'file'),
    node('z', 'あいさつ', 'src/挨拶.ts'), node('y', 'アイテム', undefined), node('x', 'éclair', 'x'), node('w', 'eclair', 'x'), node('n', '10', 'n'), node('m', '9', 'n'),
    node('u', 'Unrelated', 'other.ts')],
  edges: [edge('a', 'b'), edge('a', 'b', 'calls'), edge('a', 'b', 'includes'), edge('b', 'f', 'overrides'), edge('b', 'f', 'implements'), edge('f', 'a', '参照'),
    edge('a', 'u'), edge('a', 'missing'), edge('z', 'y', 'depends')],
};
const views = { views: [{ domain: 'Combat', implementors: ['a', 'u', 'a', 'gone'] }, { domain: ' combat ', implementors: ['z'] }, { domain: 'Items' },
  { domain: 'Null', implementors: null }, { domain: '7', implementors: ['n'] }, { domain: 'Combat', implementors: ['b', 'u'] }, { domain: 'ΟΔΟΣ', implementors: ['m'] }] };
const many = { nodes: Array.from({ length: 305 }, (_, i) => node(`n${i}`, `battle${(i * 37) % 305}`, `p${i % 7}`)),
  edges: Array.from({ length: 400 }, (_, i) => edge(`n${i % 305}`, `n${(i * 13) % 305}`, ['calls', 'includes', 'x'][i % 3])) };
const cases = [
  ['ドメイン: 実装と検索語の和', basic, views, 'domain', 'COMBAT', 'アイテム の関連処理'],
  ['ドメイン: 見つからない', basic, views, 'domain', 'Nowhere', 'battle'],
  ['ドメイン: 実装の無いドメイン', basic, views, 'domain', 'items', 'x'],
  ['ドメイン: 実装が null', basic, views, 'domain', 'null', ''],
  ['ドメイン: 名前が数字', basic, { views: [{ domain: ' 7 ', implementors: ['a'] }, ...views.views] }, 'domain', '7', ''],
  ['ドメイン: 名前が空白だけ', basic, views, 'domain', '  ', 'battle'],
  ['ドメイン: 空の名前が当たる', basic, { views: [{ domain: '', implementors: ['a'] }, { domain: ' ', implementors: ['b'] }] }, 'domain', ' ', 'éclair'],
  ['ドメイン: 空白の名前が当たる', basic, { views: [{ domain: ' ', implementors: ['b'] }] }, 'domain', '', 'zz'],
  ['ドメイン: 語末のシグマ', basic, views, 'domain', 'οδος', 'zz'],
  ['画面: 検索語だけ', basic, undefined, 'layout', 'Home', 'SRC/Battle.ts battle_start  Battle 1 あ 挨拶'],
  ['遷移: 当たらない', basic, undefined, 'transition', '[(画面)] tap → Home', 'none-of_them'],
  ['語: サロゲートの対は 1 文字でも 2 単位', { nodes: [node('k', '𠮷野家', ''), node('l', '😀', '')], edges: [] }, undefined, 'layout', '', '𠮷 😀 ½Ⅷ'],
  ['語: 結合文字で切れる', { nodes: [node('k', 'ががが', ''), node('l', 'ka\u3099', '')], edges: [] }, undefined, 'layout', '', 'か\u3099き ka\u3099 ががが'],
  ['同じ id の節', { nodes: [node('a', 'battle2', 'x'), node('a', 'battle1', 'x')], edges: [edge('a', 'a')] }, undefined, 'layout', '', 'battle'],
  ['上限で切る', many, undefined, 'layout', '', 'battle'],
  ['空のグラフ', { nodes: [], edges: [] }, { views: [] }, 'domain', 'A', 'b'],
  ['余計な形: 範囲が文字列', { nodes: [{ id: 'a', name: 'battle', kind: 'x', sourceRange: 'src' }, { id: 'b', name: 'battle', kind: 'x', sourceRange: { filePath: 3 } },
    { id: 'c', name: 'battle', kind: 'x', sourceRange: null }], edges: [] }, undefined, 'layout', '', 'battle'],
];
const bad = { null: null, 配列: [], 文字列: 'x', 節が無い: { edges: [] }, 辺が無い: { nodes: [] }, 節が配列でない: { nodes: {}, edges: [] }, 節がnull: { nodes: [null], edges: [] },
  節が配列: { nodes: [[]], edges: [] }, idが数: { nodes: [{ id: 1, name: 'a', kind: 'b' }], edges: [] }, 名前が無い: { nodes: [{ id: 'a', kind: 'b' }], edges: [] },
  辺がnull: { nodes: [], edges: [null] }, 辺の種類が無い: { nodes: [], edges: [{ from: 'a', to: 'b' }] } };
for (const [label, value] of Object.entries(bad)) cases.push([`形が違うグラフ: ${label}`, value, undefined, 'layout', '', 'x']);
const badViews = { null: null, viewsが無い: {}, viewsが配列でない: { views: {} }, 要素がnull: { views: [null] }, 名前が数: { views: [{ domain: 1 }] },
  実装が配列でない: { views: [{ domain: 'a', implementors: 'x' }] }, 実装に数: { views: [{ domain: 'a', implementors: ['x', 1] }] } };
for (const [label, value] of Object.entries(badViews)) cases.push([`形が違う domain-view: ${label}`, basic, value, 'domain', 'A', 'x']);

const graphs = [];
for (const [label, graph, view, kind, name, query] of cases) {
  const bodies = { graph: JSON.stringify(graph), view: view === undefined ? null : JSON.stringify(view) };
  const fetchImpl = async (url) => new Response(String(url).includes('/domain-view') ? bodies.view : bodies.graph, { status: 200 });
  const { result, error } = await outcome(() => fetchStudioGraph({ baseUrl: 'http://anatomia.test', token: null }, 'p', { kind, name }, query, 1000, fetchImpl));
  const text = result && JSON.stringify(result);
  graphs.push({ label, ...bodies, kind, name, query, ...(error ? { error } : { summary: result.summary,
    sha256: createHash('sha256').update(text, 'utf8').digest('hex'), ...(text.length < 5000 ? { result } : {}) }) });
}

// ── claude の入力と、出力の整え方 ──
const work = mkdtempSync(join(tmpdir(), 'pf-gen-studio-'));
const bin = join(work, 'claude');
writeFileSync(bin, `#!/usr/bin/env node
const fs = require('node:fs');
fs.writeFileSync(${JSON.stringify(join(work, 'in'))}, fs.readFileSync(0));
fs.writeSync(1, fs.readFileSync(${JSON.stringify(join(work, 'out'))}));
`, { mode: 0o700 });
const withClaude = async (output, run) => {
  writeFileSync(join(work, 'out'), output);
  return { ...(await outcome(run)), prompt: readFileSync(join(work, 'in'), 'utf8') };
};
const prompts = { suggest: [], ingest: [] };
for (const input of [
  { projectName: 'P', targetKind: 'domain', targetName: '戦闘', targetDescription: '概要', existingTitles: ['A', 'B / C'], note: '補足\n2 行目' },
  { projectName: 'P「x」', targetKind: 'scene', targetName: 'ホーム', existingTitles: [] },
  { projectName: '', targetKind: 'transition', targetName: '[(画面)] tap → 店', targetDescription: '', existingTitles: ['1'], note: '' },
]) prompts.suggest.push({ label: input.targetKind, input, prompt: (await withClaude('{}', () => suggestRequirements(bin, input))).prompt });
for (const [label, material, kind] of [['短い', '資料\n\n本文 ', 'spec-doc'], ['24,000 で切る', `${'あ'.repeat(23_998)}😀😀末尾`, 'other'],
  ['サロゲートの途中で切る', `${'い'.repeat(23_999)}😀末尾`, 'screen-list']])
  prompts.ingest.push({ label, projectName: 'P', material, kind, prompt: (await withClaude('{}', () => ingestDocuments(bin, { projectName: 'P', material, kind }))).prompt });

const requirement = { code: 'X', title: 'T', description: 'D', priority: 'must', category: 'data', preconditions: ['a', 1, null, true, { a: 1 }, [1, [2, null], 'x']],
  postconditions: 'no', acceptance: [{ text: 't', level: 'event', kind: 'negative', expression: { 式: [1, 1.5, null] } }, { text: 5, level: 'x', kind: 'x' }, 'text', 3, []] };
const outputs = {
  整った形: { requirements: [requirement], domains: [{ name: 'D', description: 'd' }], scenes: [{ name: 'S', description: 's' }] },
  何も無い: {}, 配列だけ: [],
  null: { requirements: null, domains: null, scenes: null },
  空の要素: { requirements: [{}], domains: [{}], scenes: [{ name: null, description: 0 }] },
  型ゆれ: { requirements: [{ title: 12.5, description: ['a', 'b'], priority: 'MUST', category: null, preconditions: null, postconditions: [1e21, 1e-7, -0],
    acceptance: { text: 'x' }, targetKind: 'scene', targetName: 7 }, { title: null, targetKind: 'transition', targetName: null }, 'str', 1, true, [1]],
    domains: ['x', 1, [2]], scenes: [{ name: { a: 1 }, description: [] }] },
  題名を切る: { requirements: [{ title: `${'あ'.repeat(199)}いう` }, { title: 'x'.repeat(201) }] },
  要件が配列でない: { requirements: { map: 1 } }, 要件が文字列: { requirements: 'abc' }, 要件が偽: { requirements: false }, 要素がnull: { requirements: [null] },
  受け入れにnull: { requirements: [{ acceptance: [null] }] }, 文字列にできない: { requirements: [{ title: { toString: 1 } }] },
  配列の中の文字列にできない: { requirements: [{ preconditions: [[{ toString: null }]] }] },
  ドメインが配列でない: { domains: 1 }, ドメインがnull: { domains: [null] }, シーンが配列でない: { scenes: 'x' }, シーンがnull: { scenes: [null] },
};
const title = (text) => `{"requirements":[{"title":${text}}]}`;
const texts = {
  囲みの中: `説明 [1]\n\`\`\`json\n${title('"a"')}\n\`\`\`\n以上 {}`, 閉じない囲み: `\`\`\`json\n${title('"b"')}`, 空の囲み: `\`\`\`\`\`\` ${title('"c"')}`, 前後の文: `前 ${title('"d"')} 後`,
  無い: `ありません。${'長い'.repeat(300)}`, 空: ' \n', 閉じだけ: '} {', 途中で終わる: '{"requirements":[{"title":"x"}', 余計なカンマ: title('"x",'), 引用符が違う: "{'requirements':[]}",
  改行入りの文字列: title('"1 行目\n2 行目"'), 長い誤り: `{"requirements":[${'"あ",'.repeat(300)}]}`, 二つの値: '{} 続き {}',
  桁あふれ: title('1e400'), 大きな整数: title('12345678901234567890'), 同じキー: '{"requirements":[{"title":"x"}],"requirements":[{"title":"y"}]}',
  数字のキー: '{"requirements":[{"acceptance":[{"text":"t","expression":{"b":1,"10":2,"2":3}}]}]}',
  深い入れ子: `{"requirements":[{"acceptance":[{"expression":${'['.repeat(300)}${']'.repeat(300)}}]}]}`,
};
const normalized = [];
for (const [label, output] of [...Object.entries(outputs).map(([label, value]) => [label, JSON.stringify(value)]), ...Object.entries(texts)]) {
  const suggest = await withClaude(output, () => suggestRequirements(bin, { projectName: 'P', targetKind: 'domain', targetName: 'T' }));
  const ingest = await withClaude(output, () => ingestDocuments(bin, { projectName: 'P', material: 'm', kind: 'other' }));
  normalized.push({ label, output, suggest: suggest.error ?? suggest.result.requirements, ingest: ingest.error ?? ingest.result });
}
rmSync(work, { recursive: true, force: true });
process.stdout.write(`${JSON.stringify({ unicode: process.versions.unicode, words: ranges, graphs, prompts, normalized })}\n`);
