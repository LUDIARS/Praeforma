// native/tests/text_tests.cpp が突き合わせる期待値を、Node 版の実装から作る。
//   node --import tsx native/tools/gen-text-fixtures.mjs > native/tests/fixtures/text.json
// (server の依存に tsx があるので、リポジトリの root で実行する)
import { parseSpecTerms, specTermIssues } from '../../shared/spec-terms.ts';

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
process.stdout.write(JSON.stringify({ allLower, lower, specTerms, pgTimestamps }, null, 1) + '\n');
