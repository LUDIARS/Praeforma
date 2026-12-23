// native/tests/areas/10_v8_json_error_tests.cpp が突き合わせる期待値を、Node の JSON.parse から作る。
//   node native/tools/gen-10-v8-json-error.mjs > native/tests/fixtures/10-v8-json-error.json
//   node native/tools/gen-10-v8-json-error.mjs --count 200000 --seed 3 > /tmp/many.json   (手元で多めに確かめる。PF_V8_JSON_CASES で渡す)
// 1 件 = [入力, message を JSON.stringify した文字列 | null (読める)]。message は UTF-16 の途中で切れることがあるので、
// 文字列のまま持たず \ud83d の表記が残る形にする。
import { parseArgs } from 'node:util';

const { values } = parseArgs({ options: { count: { type: 'string', default: '1200' }, seed: { type: 'string', default: '10' } } });

const fixed = [
  // 終わりが足りない
  '', ' ', '\n', '{', '[', '{"a"', '{"a" ', '{"a":', '{"a":1', '{"a":1,', '[1', '[1,', '"', '"abc', '"\\', '"\\u', '"\\u1', '"\\u12', '"\\u123', '-', 't', 'tru', 'fals', 'nul',
  // 区切りとキー
  '{a:1}', "{'a':1}", '{"a" 1}', '{"a",1}', '{"a":1 "b":2}', '{"a":1,}', '{"a":1,b:2}', '{"a":1]', '{,}', '{1:2}', '{:1}', '[1 2]', '[1,]', '[,1]', '[1}', '[}', '{]', ':', ',', '}', ']',
  '[{"name":"spawn"}{"name":"hit"}]', '{"sequence":[{"name":"spawn"},{"name":"hit_player"}],"within_ms":5000', '{"count":{"name":"hit"},"ge":}',
  // 文字列
  '"a\nb"', '"a\tb"', '"a\u0000b"', '"a\u001fb"', '"a\u007fb"', '"\\x"', '"\\ "', '"\\é"', '"\\ÿ"', '"\\Ā"', '"\\敵"', '["あ","\\😀",1,2,3,4,5,6]', "\"\\'\"", '"\\u12G4"', '"\\u12"', '"\\uD83D"', '"\\\n"', '{"a\nb":1}', '{"\\q":1}', '{"a":"b\tc"}',
  // 数
  '01', '-01', '00', '1.', '1.a', '.5', '+1', '-a', '--1', '1e', '1E', '1e+', '1e-x', '1ea', '1.5e', '0x10', '1_000', '1 2', '-Infinity', '[-]', '[1.,2]', '{"a":01}',
  // 語
  'trux', 'tru1', 'tru"', 'tru-', 'tru ', 'True', 'nulL', 'truefalse', 'null1', 'NaN', 'Infinity', 'undefined', '[object Object]', ' NaN', 'NaN ', '[NaN]', '{"a":undefined}', '[object Obj]',
  // 後ろの余り
  '{} x', '{}{}', '[] ,', '"a" "b"', '1,2', 'null // メモ', '{"a":1};', '```json\n{}\n```',
  // 行と列
  '{\n  "a": 1,\n}', '{\r\n  "a": 1,\r\n}', '{\r"a":1,\r}', '\n\n\n[1 2]', '{"a":\r\n\r\n', '{"a":1\r\nb', '{\n"a"\n1}', '\r\n\r\n{"a":\r1\r\n,}', '\u2028[1 2]', '{"a":"\u2028" 1}', '"\r', '[1\r', '[1\r\n2', '[1\n\r2',
  // 前後の切り取り (全体 20 と 21 文字、位置 9・10・11、後ろから 9〜11)
  'x1234567890123456789', 'x12345678901234567890', ...Array.from({ length: 21 }, (_, i) => `${' '.repeat(i)}x${'1'.repeat(20 - i)}`),
  ...Array.from({ length: 20 }, (_, i) => `${' '.repeat(i)}x${'1'.repeat(19 - i)}`),
  // 日本語・絵文字・BOM
  '敵が出る', '{"sequence": 敵が出てから当たるまで}', '「spawn」のあとに「hit」が来ること。5 秒以内', '😀', '[1,2,3,4,5,6,"aaaaaa",😀,"bbbbbbbbbbbbbbbb"]', '["😀😀😀😀😀",x,"😀😀😀😀😀"]', '[ "😀😀😀😀😀",x,"😀😀😀😀😀"]',
  '\uFEFF{}', '\uFEFF{"sequence":[{"name":"spawn"}]}', '｛"a":1｝', '{"a":1、"b":2}', '{“a”:1}', '\u3000{}', '\u00a0{}', '\u000b{}',
  // 読めるもの
  '{}', '[]', ' { } ', '0', '-0', '-0.5e+10', '"\\u00e9\\ud83d\\ude00"', 'null', '{"sequence":[{"name":"敵"}],"within_ms":1e3}', '"\u2028"', '"\u007f"',
  `${'['.repeat(6000)}${']'.repeat(6000)}`, `${'{"a":'.repeat(3000)}x`,
];

// 正しい式から 1〜3 か所を壊す
const bases = [
  '{"sequence":[{"name":"spawn"},{"name":"hit_player"}],"within_ms":5000}',
  '{ "count": { "name": "hit" },\n  "ge": 3,\r\n  "within_ms": 10000 }',
  '{"within_ms":1000,"must_emit":{"name":"ready"}}',
  '[true,false,null,-1.5e-7,0,"\\u3042\\n",{"敵":"😀 が出る"}]',
  '"短い"', '{"a":[1,2,[3,{"b":null}]]}', '-12.5E+3', '{\r"x":\r"y"\r}',
];
const pool = ['{', '}', '[', ']', ':', ',', '"', '\\', '\\u', 'u', '0', '1', '9', '-', '+', '.', 'e', 'E', 't', 'true', 'nul', 'N', ' ', '\n', '\r', '\r\n', '\t', '\u0001', '\u007f', 'x', 'é', '敵', '😀', '\uFEFF', '/', "'"];
let state = Number(values.seed) >>> 0;
const rand = (n) => { state = (Math.imul(state, 1664525) + 1013904223) >>> 0; return Math.floor((state / 2 ** 32) * n); };
const random = [];
while (random.length < Number(values.count)) {
  // コードポイントで扱い、入力に対にならないサロゲートを作らない (UTF-8 で渡るので実際にも来ない)
  const chars = [...bases[rand(bases.length)]];
  for (let n = 1 + rand(3); n > 0; n -= 1) {
    const at = rand(chars.length + 1);
    const kind = rand(4);
    if (kind === 0) chars.splice(at, 1 + rand(3));
    else if (kind === 1) chars.splice(at, 0, pool[rand(pool.length)]);
    else if (kind === 2) chars.splice(at, 1, pool[rand(pool.length)]);
    else chars.length = at;
  }
  random.push(chars.join(''));
}

function messageOf(text) {
  try {
    JSON.parse(text);
    return null;
  } catch (e) {
    return JSON.stringify(e.message);
  }
}
const cases = [...fixed, ...random].map((input) => {
  const message = messageOf(input);
  // 大きい文字列の一部を読ませても (V8 の sliced string) 同じ文言になることを確かめておく
  if (messageOf(`${'\n'.repeat(40)}${input}${'\n'.repeat(40)}`.slice(40, 40 + input.length)) !== message) throw new Error(`sliced string differs: ${JSON.stringify(input)}`);
  return [input, message];
});
process.stdout.write(`{"node":${JSON.stringify(process.versions.v8.split('.').slice(0, 2).join('.'))},"cases":[\n${cases.map((c) => JSON.stringify(c)).join(',\n')}\n]}\n`);
