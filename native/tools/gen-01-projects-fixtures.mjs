#!/usr/bin/env node
// projects の更新で使う anatomia_repo の形 (server/src/routes/projects.ts の updateSchema) の期待値を、Node の正規表現そのものから作る。
//   node native/tools/gen-01-projects-fixtures.mjs   → native/tests/fixtures/01-projects.json
import { readFileSync, writeFileSync } from 'node:fs';

const source = readFileSync(new URL('../../server/src/routes/projects.ts', import.meta.url), 'utf8');
const literal = /anatomia_repo: z\.string\(\)\.regex\(\/(.+)\/\)\.nullish\(\)/.exec(source);
if (!literal) throw new Error('anatomia_repo の正規表現が projects.ts に見つからない');
const pattern = new RegExp(literal[1]);

const segments = ['a', 'Z9', '0', 'a.b_c-d', '.a', '_a', '-a', 'a.', 'a-', '..', '', 'a b', 'あ', 'a\n', '\na', 'a\u0000', 'é', 'a%2Fb', 'a\\b', 'x'.repeat(300)];
const samples = [...segments, ...segments.flatMap((left) => segments.map((right) => `${left}/${right}`)), 'a/b/c', '/a/b', 'a//b', 'https://x.example.test/a'];
const cases = [...new Set(samples)].map((text) => ({ text, ok: pattern.test(text) }));
writeFileSync(new URL('../tests/fixtures/01-projects.json', import.meta.url), `${JSON.stringify({ anatomia_repo: cases }, null, 1)}\n`);
console.log(`${cases.length} cases, ${cases.filter((c) => c.ok).length} ok`);
