// node native/tools/gen-collate-fixtures.mjs > native/tests/fixtures/collate.json
import assert from 'node:assert/strict';

assert.equal(new Intl.Collator().resolvedOptions().locale, 'en-US');
const pairs = [
  ['a', 'A'], ['B-2', 'B10'], ['B2', 'B10'], ['a_b', 'a-b'],
  ['あ', 'ア'], ['あ', 'い'], ['ア', '画面'], ['亜', '一'],
  ['が', 'か\u3099'], ['ガ', 'カ\u3099'], ['か', 'が'],
  ['a\u0315\u0300', 'a\u0300\u0315'], ['', ''], ['', 'あ'],
  ['😀', '😁'], ['𠮷', '吉'], ['a\0b', 'a\0c'],
];
const cases = pairs.map(([a, b]) => [a, b, a.localeCompare(b), a.localeCompare(b, 'ja')]);
console.log('[\n' + cases.map(row => '  ' + JSON.stringify(row)).join(',\n') + '\n]');
