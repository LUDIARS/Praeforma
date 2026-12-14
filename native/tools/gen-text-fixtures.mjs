// native/tests/text_tests.cpp が突き合わせる期待値を、Node 版の実装から作る。
//   node --import tsx native/tools/gen-text-fixtures.mjs > native/tests/fixtures/text.json
// (server の依存に tsx があるので、リポジトリの root で実行する)
import { contractsSchema, measurementsSchema, parseSpecTerms, specTermIssues } from '../../shared/spec-terms.ts';
import { lastUpdateFromReflog } from '../../server/src/lib/project-git-activity.ts';
import { getQueryParam } from 'hono/utils/url';
import { z } from 'zod';

// toLowerCase: 全コードポイント (サロゲート除く) を 1 本の文字列に並べたものと、Σ の文脈
const all = [];
for (let cp = 0; cp <= 0x10ffff; cp++) {
  if ((cp >= 0xd800 && cp <= 0xdfff) || cp === 0x3a3) continue;
  all.push(String.fromCodePoint(cp));
}
// 全コードポイントの結果は大きいので、UTF-8 の FNV-1a 64 だけを持つ
const fnv1a64 = (text) => {
  let h = 0xcbf29ce484222325n;
  for (const byte of Buffer.from(text, 'utf8')) h = BigInt.asUintN(64, (h ^ BigInt(byte)) * 0x100000001b3n);
  return h.toString(16).padStart(16, '0');
};
const allLower = { fnv1a64: fnv1a64(all.join('').toLowerCase()) };
const lowerInputs = [
  'ΑΣ', 'ΑΣ Β', 'Σ', 'ΑΣ.', 'ΑΣ́', 'Α.Σ', 'ΑΣΑ', 'ΣΑ', 'ΆΣ', 'aΣ', '1Σ', 'ΑΣ́Β', 'ΑΣ:', 'ΑΣ\'Α',
  'İstanbul', 'ẞ', 'DŽ', 'Ǆ', 'ǅ', '𐐀𐐁', 'ＡＢＣ', 'Latency P95', '応答時間',
];
const lower = lowerInputs.map((input) => [input, input.toLowerCase()]);

// normalize('NFKC'): 全コードポイントを並べた 1 本と、結合文字・ハングル・半角カナを混ぜた乱数列 (改行で区切る)
const allNfkc = { fnv1a64: fnv1a64(all.join('').normalize('NFKC')) };
const nfkcPool = [];
for (let cp = 0; cp <= 0x10ffff; cp++) {
  if (cp >= 0xd800 && cp <= 0xdfff) continue;
  const ch = String.fromCodePoint(cp);
  if (ch.normalize('NFD') !== ch || /\p{M}/u.test(ch)) nfkcPool.push(cp);
}
nfkcPool.push(0x41, 0x61, 0x1100, 0x1161, 0x11a8, 0xac00, 0x30ab, 0xff76, 0xff9e, 0x3099, 0x309a, 0x3a3);
let seed = 7;
const rand = (n) => { seed = (Math.imul(seed, 1103515245) + 12345) >>> 0; return seed % n; };
const nfkcRandom = [];
for (let i = 0; i < 20000; i++) nfkcRandom.push(String.fromCodePoint(...Array.from({ length: 1 + rand(6) }, () => nfkcPool[rand(nfkcPool.length)])));
// C++ 側が同じ列を作れるよう、候補は範囲で、乱数は線形合同法の種で渡す
const poolRanges = [];
for (const cp of nfkcPool) {
  const last = poolRanges[poolRanges.length - 1];
  if (last && last[1] + 1 === cp) last[1] = cp; else poolRanges.push([cp, cp]);
}
const nfkcMixed = { pool: poolRanges, seed: 7, count: nfkcRandom.length, input: fnv1a64(nfkcRandom.join('\n')), fnv1a64: fnv1a64(nfkcRandom.map((x) => x.normalize('NFKC')).join('\n')) };
const nfkcInputs = ['ﾌﾟﾛｼﾞｪｸﾄ', 'ＡＢＣ１２３', '㍿', 'ﬁ', 'é', 'é', '각', '각', 'ṩ', 'ṩ', '①', 'Å', '\u0344'];
const nfkc = nfkcInputs.map((input) => [input, input.normalize('NFKC')]);

const m = (o) => ({ id: 'm1', subject: '', metric: 'latency', unit: 'ms', method: '', period: '', target: '', observed: null, ...o });
const c = (o) => ({ id: 'c1', subject: '', condition: '', judgement: '', reward: { content: '', amount: null, unit: null }, grantTiming: '', exceptions: '', ...o });
const specCases = [
  [[], []],
  [null, null],
  [JSON.stringify([m({ target: ' p95 < 200ms ' })]), '[]'],
  [[m({}), m({ id: 'm2', metric: 'LATENCY', unit: 's' }), m({ id: 'm3', metric: ' Latency ', period: '7日' })], []],
  [[m({ observed: { value: 0, unit: 'sec', observedAt: null, ref: 'log' } })], []],
  [[m({ observed: { value: 1e21, unit: 'ms', observedAt: '2026-01-01', ref: 'x' }, target: 'ok' })], []],
  [[m({ subject: 'A', metric: 'ΑΣ' }), m({ id: 'm2', subject: 'A', metric: 'ας', unit: 's' })], []],
  [[m({ subject: ' A ', metric: 'İ' }), m({ id: 'm2', subject: 'A', metric: 'i̇', unit: 's' })], []],
  [[], [c({}), c({ id: 'c2', subject: '報酬', condition: '勝利', judgement: 'ログ', reward: { content: 'コイン', amount: 0.1, unit: '' }, grantTiming: '即時' })]],
  [[], [c({ reward: { content: 'x', amount: -0, unit: null } })]],
  [[], [c({ reward: { content: 'x', amount: 12345678901234567890, unit: '  ' } })]],
  // 壊れた値は例外 (Node は 500)
  [[m({ extra: 1 })], []],
  [[m({}), m({})], []],
  [[m({ id: ' ' })], []],
  [[m({ metric: 'x'.repeat(201) })], []],
  [[m({ metric: '😀'.repeat(100) })], []],
  [[m({ metric: '😀'.repeat(101) })], []],
  [[m({ unit: 1 })], []],
  [[], [c({ reward: { content: '', amount: null } })]],
  ['not json', []],
  [{}, []],
  [Array.from({ length: 51 }, (_, i) => m({ id: `m${i}`, target: 't' })), []],
  [[m({ observed: { value: '1', unit: 'ms', observedAt: null, ref: 'x' } })], []],
];
const specTerms = specCases.map(([measurements, contracts]) => {
  try {
    return { measurements, contracts, issues: specTermIssues(parseSpecTerms(measurements, contracts)) };
  } catch {
    return { measurements, contracts, throws: true };
  }
});
// Postgres の timestamptz のテキスト出力を new Date() に当てた結果 (Drizzle の PgTimestamp)
const pgTimestampInputs = [
  '2026-12-14 09:00:00+00', '2026-12-14 09:00:00.123456+00', '2026-12-14 09:00:00.1+00', '2026-12-14 09:00:00.999999+00',
  '2026-12-14 09:00:00.0005+00', '1969-12-31 23:59:59.9995+00', '1970-01-01 00:00:00+00', '2026-12-14 18:00:00.5+09',
  '2026-12-14 09:00:00-03', '2026-12-14 09:00:00+05:30', '2026-12-14 09:00:00-09:30', '2026-12-14 09:00:00+14',
  '0049-06-01 00:00:00+00', '0050-06-01 00:00:00+00', '0099-01-01 00:00:00+00', '0100-06-01 00:00:00+00',
  '0999-06-01 00:00:00+00', '1000-01-01 00:00:00+00', '1600-02-29 12:34:56.789+00', '2000-02-29 00:00:00+00',
  '9999-12-31 23:59:59.999999+00', '9999-12-31 23:59:59.999999-01', '10000-01-01 00:00:00+00', '294276-12-31 23:59:59.999999+00',
  '1883-11-18 12:00:00+05:53:28', '0001-01-01 00:00:00+00 BC', 'infinity', '-infinity',
];
const pgTimestamps = pgTimestampInputs.map((input) => [input, JSON.stringify(new Date(input))]);
// reflog の行 (lastUpdateFromReflog)。投げるもの (Date の範囲外) は throws
const reflogLine = (ts, msg, sep = ' ', zone = '+0900') => `${'0'.repeat(40)} ${'1'.repeat(40)} A <a@example.invalid>${sep}${ts}${sep}${zone}\t${msg}`;
const reflogInputs = [
  reflogLine('1790000000', 'commit: a'), reflogLine('179000000', 'commit: a'), reflogLine('17900000', 'commit: a'),
  [reflogLine('1790000000', 'commit: a'), reflogLine('1790000100', 'checkout: moving')].join('\n'),
  [reflogLine('1790000000', 'commit: a'), reflogLine('1790000100', 'checkout: moving'), ''].join('\r\n'),
  reflogLine('1790000000', 'commit: a\rb'), [reflogLine('1790000000', 'commit: ok'), reflogLine('1790000100', 'commit: a\u2028b')].join('\n'),
  reflogLine('1790000000', 'commit: a', '\u00a0'), reflogLine('1790000000', 'commit: a', '\u3000', '-0130'),
  reflogLine('1790000000', 'commit: a', ' ', '0900'), reflogLine('1790000000', 'commit: a', ' ', '+090'),
  reflogLine('8640000000000', 'commit: a'), reflogLine('8640000000001', 'commit: a'), reflogLine('9'.repeat(400), 'commit: a'),
  [reflogLine('1790000000', 'commit: a'), reflogLine('9'.repeat(30), 'checkout: x')].join('\n'),
  [reflogLine('1790000000', 'commit: a'), reflogLine('9'.repeat(30), 'commit: x')].join('\n'),
  ` 1790000000 +0900\tx 1790000100 +0900\tcheckout: y`, ` 1790000000 +0900\tcheckout: 1790000100 +0900\tz`,
  '', '壊れた行', `\ufeff1790000000 +0000\tcommit`, ` 0001790000000 +0000\tcommit`, ` 000000000 +0000\tcommit`,
];
const reflog = reflogInputs.map((input) => {
  try { return [input, lastUpdateFromReflog(input)]; } catch { return [input, 'throws']; }
});
// c.req.query(key) (Hono の getQueryParam)。値が無ければ null
const queryCases = [
  ['', 'q'], ['q=1', 'q'], ['q=1&q=2', 'q'], ['a=1&q=2', 'q'], ['qq=1&q=2', 'q'], ['q', 'q'], ['q&x=1', 'q'], ['q=', 'q'],
  ['x=1?q=2', 'q'], ['q=a+b', 'q'], ['q=a%20b', 'q'], ['q=%E6%97%A5', 'q'], ['q=%E6%97', 'q'], ['q=%ZZ%41', 'q'], ['q=%41%E6%97%A5%FF%42', 'q'],
  ['%71=1', 'q'], ['%71=1&q=2', 'q'], ['q=2&%71=1', 'q'], ['a+b=1', 'a b'], ['=1&q=3', 'q'], ['&&q=4', 'q'], ['q=%ED%A0%80', 'q'],
  ['q=%C0%AF', 'q'], ['q=%F4%90%80%80', 'q'], ['q=%F0%9F%98%80', 'q'], ['q=100%', 'q'], ['q=%2', 'q'], ['q=a=b', 'q'], ['limit=1&limit=2', 'limit'],
  ['x=%25&q=%2B', 'q'], ['%2=1&q=5', 'q'], ['q=%E3%80%80tie', 'q'], ['team=Org-C&q=linked', 'team'],
];
const query = queryCases.map(([raw, key]) => [raw, key, getQueryParam(`http://127.0.0.1:1/api/x${raw === '' ? '' : `?${raw}`}`, key) ?? null]);
// zod: server/src/routes/domains.ts の registrationSchema / updateSchema と同じ定義 (native/tests/input_tests.cpp も同じものを組む)
const requiredAttrSchema = z.object({
  name: z.string().min(1),
  type: z.enum(['string', 'number', 'boolean', 'enum']),
  default: z.unknown().optional(),
  enum: z.array(z.string()).optional(),
});
const domainCreate = z.object({
  name: z.string().min(1).max(200),
  description: z.string().max(2000).nullish(),
  color: z.string().regex(/^#[0-9a-fA-F]{6}$/).optional(),
  icon: z.string().max(80).nullish(),
  parent_id: z.string().nullish(),
  max_count: z.number().int().positive().nullish(),
  required_attrs: z.array(requiredAttrSchema).optional(),
  anatomia_domain: z.string().min(1).max(120).nullish(),
});
const domainRegistration = domainCreate.extend({
  definition: z.object({ kind: z.enum(['core', 'business']), value: z.string().trim().min(1).max(4000) }).optional(),
});
// unions: server/src/routes/layouts.ts の positionSchema と同じ形 (z.union([length(3), length(4)]))
const position = z.union([z.array(z.number()).length(3), z.array(z.number()).length(4)]);
const unions = z.object({
  p: position.optional(),
  items: z.array(z.object({ p: position.optional(), k: z.enum(['a', 'b']).optional(), n: z.number().int().min(0).optional() })).optional(),
});
// specTerms: shared/spec-terms.ts の measurementsSchema / contractsSchema そのもの (strict・finite・superRefine)
const specTermsZod = z.object({ measurements: measurementsSchema.optional(), contracts: contractsSchema.optional() });
const zodSchemas = { domainRegistration, domainUpdate: domainCreate.partial(), unions, specTerms: specTermsZod, arrays: z.object({ exact: z.array(z.number()).length(4).optional(), few: z.array(z.string()).min(2).max(3).optional(), n: z.number().min(-1.5).max(10).optional() }) };
const zodInputs = [
  null, 'x', 1, [], {}, { name: '' }, { name: 'a'.repeat(201) }, { name: '😀'.repeat(100) }, { name: '😀'.repeat(101) }, { name: 1 },
  { name: 'ok', color: '#12345g', icon: null, description: null, parent_id: 3 }, { name: 'ok', color: '#123456\n' }, { name: 'ok', color: '#AbCdEf' },
  { name: 'ok', max_count: 0 }, { name: 'ok', max_count: -1.5 }, { name: 'ok', max_count: 1.5 }, { name: 'ok', max_count: 1e300 }, { name: 'ok', max_count: '1' },
  { name: 'ok', required_attrs: [{ name: '', type: 'x', extra: 1 }, { name: 'n', type: 'enum', enum: ['a', 1] }, 'bad', { type: 'number', default: { a: [1] } }] },
  { name: 'ok', required_attrs: {} }, { name: 'ok', anatomia_domain: '' }, { name: 'ok', definition: { kind: 'core', value: '  ' } },
  { name: 'ok', definition: { kind: 'other', value: ' v ' } }, { name: 'ok', definition: { kind: 'business', value: ' v ', extra: true }, unknown: 1 },
  { name: 'ok', definition: null }, { name: 'x', description: 'd'.repeat(2001), icon: 'i'.repeat(81) },
  { name: 'ok', exact: [1, 2, 3], few: ['a'], n: -2 }, { exact: [1, 2, 3, 4, 5], few: ['a', 'b', 'c', 'd'], n: 11 }, { exact: 'x', few: [1, 2], n: true },
  { p: [1, 2, 3] }, { p: [1, 2, 3, 4] }, { p: [1, 2] }, { p: [1, 'x', 3] }, { p: [1, 'x'] }, { p: 'x' }, { p: [1, 2, 3, 4, 5] }, { p: null },
  { items: [{ p: [1, 2], k: 'c' }, { p: ['a'] }, { k: 'a', n: -1 }, { n: 1.5, p: [0, 0, 0] }, 'x', { p: {} }] },
  { measurements: [] , contracts: [] },
  { measurements: [{ id: ' m1 ', subject: '', metric: ' fps ', unit: 'fps', method: '', period: '', target: '', observed: null }] },
  { measurements: [{ id: 'm1', subject: '', metric: 'fps', unit: 'fps', method: '', period: '', target: '', observed: { value: 60, unit: 'fps', observedAt: null, ref: 'r', extra: 1 } }] },
  { measurements: [{ id: 'm1', metric: 'x', unit: 'u', b: 1, 2: 1, a: 1 }] },
  { measurements: [{ id: 'm', subject: '', metric: 'x', unit: 'u', method: '', period: '', target: '', observed: null }, { id: ' m ', subject: '', metric: '', unit: 'u', method: '', period: '', target: '', observed: null }, { id: 'm', subject: '', metric: 'y', unit: 'u', method: '', period: '', target: '', observed: null }] },
  { measurements: [{ id: 'm', subject: '', metric: 'x', unit: 'u', method: '', period: '', target: '', observed: null }, { id: 'm', subject: 3 }] },
  { contracts: [{ id: 'c', subject: '', condition: '', judgement: '', reward: { content: 'x', amount: null }, grantTiming: '', exceptions: '' }, { id: 'c', subject: '', condition: '', judgement: '', reward: { content: '', amount: 2, unit: 'yen', z: 0 }, grantTiming: '', exceptions: '' }] },
  { contracts: Array.from({ length: 51 }, (_, i) => ({ id: `c${i % 50}`, subject: '', condition: '', judgement: '', reward: { content: '', amount: null, unit: null }, grantTiming: '', exceptions: '' })) },
];
const zodCases = [];
for (const [schemaName, schema] of Object.entries(zodSchemas)) {
  for (const input of zodInputs) {
    const r = schema.safeParse(input);
    zodCases.push({ schema: schemaName, input, ...(r.success ? { data: r.data } : { flatten: r.error.flatten() }) });
  }
}
process.stdout.write(JSON.stringify({ allLower, lower, allNfkc, nfkcMixed, nfkc, specTerms, pgTimestamps, reflog, query, zod: zodCases }, null, 1) + '\n');
