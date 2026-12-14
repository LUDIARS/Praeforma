// JS の String.prototype.toLowerCase と同じ結果を C++ で出すための表を、走っている Node から作る。
//   node native/tools/gen-js-lower.mjs > native/src/pf/text/js_lower_table.inc
// 文脈に依らない写像 (1 文字 → 1〜3 文字) と、Final_Sigma の判定に使う Cased / Case_Ignorable の範囲を出す。
// Node (V8/ICU) の Unicode 版が変わったら作り直す。
const maps = [];
for (let cp = 0; cp <= 0x10ffff; cp++) {
  if (cp >= 0xd800 && cp <= 0xdfff) continue;
  if (cp === 0x03a3) continue; // Σ は文脈で σ / ς が変わる。C++ 側で扱う
  const s = String.fromCodePoint(cp);
  const l = s.toLowerCase();
  if (l !== s) maps.push([cp, [...l].map((c) => c.codePointAt(0))]);
}
const ranges = (re) => {
  const out = [];
  let start = -1;
  for (let cp = 0; cp <= 0x110000; cp++) {
    const hit = cp <= 0x10ffff && !(cp >= 0xd800 && cp <= 0xdfff) && re.test(String.fromCodePoint(cp));
    if (hit && start < 0) start = cp;
    if (!hit && start >= 0) { out.push([start, cp - 1]); start = -1; }
  }
  return out;
};
const cased = ranges(/^[\p{Lowercase}\p{Uppercase}\p{Lt}]$/u);
// Case_Ignorable = Mn | Me | Cf | Lm | Sk | Word_Break ∈ {MidLetter, MidNumLet, Single_Quote}
const wb = [0x27, 0x2e, 0x3a, 0xb7, 0x387, 0x55f, 0x5f4, 0x2018, 0x2019, 0x2024, 0x2027, 0xfe13, 0xfe52, 0xfe55, 0xff07, 0xff0e, 0xff1a];
const ignorableRe = /^[\p{Mn}\p{Me}\p{Cf}\p{Lm}\p{Sk}]$/u;
const ignorable = ranges({ test: (s) => ignorableRe.test(s) || wb.includes(s.codePointAt(0)) });
const hex = (n) => `0x${n.toString(16)}`;
const lines = [];
lines.push(`// 生成物。native/tools/gen-js-lower.mjs (Node ${process.versions.node}, ICU ${process.versions.icu}, Unicode ${process.versions.unicode})`);
lines.push('static constexpr LowerMap kLowerMaps[] = {');
for (const [cp, to] of maps) lines.push(`  {${hex(cp)}, ${to.length}, {${[...to, 0, 0].slice(0, 3).map(hex).join(', ')}}},`);
lines.push('};');
for (const [name, list] of [['kCased', cased], ['kCaseIgnorable', ignorable]]) {
  lines.push(`static constexpr CodeRange ${name}[] = {`);
  for (const [a, b] of list) lines.push(`  {${hex(a)}, ${hex(b)}},`);
  lines.push('};');
}
process.stdout.write(lines.join('\n') + '\n');
