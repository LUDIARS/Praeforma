// JS の String.prototype.normalize('NFKC') と同じ結果を C++ で出すための表を、走っている Node から作る。
//   node native/tools/gen-js-nfkc.mjs > native/src/pf/text/js_nfkc_table.inc
// JS からは結合クラス (ccc) も正準分解の対も直接は引けないので、normalize の振る舞いから求める。
//  - 互換分解: NFKD が自分と違う文字の完全分解 (ハングル音節は C++ 側で計算する)
//  - 結合クラス: NFD が並べ替えるかどうかで順序だけを求め、順位 (1〜) を振る。正準順序と遮断の判定には順序だけで足りる
//  - 合成: NFC で自分に戻る正準分解ありの文字 (一次合成文字) を、(先頭, 結合文字) の対にする
// 表を作ったあと、Node と同じ結果になることをこの中で確かめる (違えば止まる)。
// Node (V8/ICU) の Unicode 版が変わったら作り直す。
const isHangulSyllable = (cp) => cp >= 0xac00 && cp <= 0xd7a3;
const cps = (s) => [...s].map((c) => c.codePointAt(0));
const str = (list) => String.fromCodePoint(...list);
const all = [];
for (let cp = 0; cp <= 0x10ffff; cp++) if (!(cp >= 0xd800 && cp <= 0xdfff)) all.push(cp);

// 互換分解
const decomp = [];
for (const cp of all) {
  if (isHangulSyllable(cp)) continue;
  const s = String.fromCodePoint(cp);
  const d = s.normalize('NFKD');
  if (d !== s) decomp.push([cp, cps(d)]);
}

// 結合クラスの順序。分解されない文字だけが分解後の列に現れる
const swaps = (a, b) => str([a, b]).normalize('NFD') === str([b, a]);
const LOWEST = 0x0334; // ccc 1
const HIGHEST = 0x0345; // ccc 240
if (!swaps(HIGHEST, LOWEST)) throw new Error('reference marks do not reorder');
const marks = [];
for (const cp of all) {
  const s = String.fromCodePoint(cp);
  if (s.normalize('NFKD') !== s) continue;
  if (cp === LOWEST || cp === HIGHEST || swaps(cp, LOWEST) || swaps(HIGHEST, cp)) marks.push(cp);
}
const cmp = (a, b) => (swaps(a, b) ? 1 : swaps(b, a) ? -1 : 0);
marks.sort(cmp);
const ranks = [];
let rank = 0;
for (let i = 0; i < marks.length; i++) {
  if (i === 0 || cmp(marks[i - 1], marks[i]) !== 0) rank++;
  ranks.push([marks[i], rank]);
}

// 合成の対
const compose = [];
for (const cp of all) {
  if (isHangulSyllable(cp)) continue;
  const s = String.fromCodePoint(cp);
  if (s.normalize('NFC') !== s) continue;
  const d = cps(s.normalize('NFD'));
  if (d.length < 2) continue;
  let found = null;
  for (let i = d.length - 1; i >= 1 && !found; i--) {
    const rest = d.filter((_, j) => j !== i);
    const first = cps(str(rest).normalize('NFC'));
    if (first.length === 1 && str([first[0], d[i]]).normalize('NFC') === s) found = [first[0], d[i], cp];
  }
  if (!found) throw new Error(`no composition pair for ${cp.toString(16)}`);
  compose.push(found);
}
compose.sort((x, y) => x[0] - y[0] || x[1] - y[1]);
for (let i = 1; i < compose.length; i++) {
  if (compose[i][0] === compose[i - 1][0] && compose[i][1] === compose[i - 1][1]) throw new Error('duplicate composition pair');
}

// 表と同じ手順の NFKC を JS で書き、Node の normalize と突き合わせる
const decompMap = new Map(decomp);
const rankMap = new Map(ranks);
const composeMap = new Map(compose.map(([a, b, c]) => [`${a},${b}`, c]));
const SBase = 0xac00, LBase = 0x1100, VBase = 0x1161, TBase = 0x11a7, LCount = 19, VCount = 21, TCount = 28, NCount = 588, SCount = 11172;
const ccc = (cp) => rankMap.get(cp) ?? 0;
function nfkc(list) {
  const out = [];
  for (const cp of list) {
    if (isHangulSyllable(cp)) {
      const s = cp - SBase;
      out.push(LBase + Math.floor(s / NCount), VBase + Math.floor((s % NCount) / TCount));
      if (s % TCount) out.push(TBase + (s % TCount));
    } else out.push(...(decompMap.get(cp) ?? [cp]));
  }
  for (let i = 1; i < out.length; i++) {
    const c = ccc(out[i]);
    if (!c) continue;
    let j = i;
    while (j > 0 && ccc(out[j - 1]) > c) { [out[j - 1], out[j]] = [out[j], out[j - 1]]; j--; }
  }
  const res = [];
  let starter = -1, lastCcc = 0;
  for (const cp of out) {
    const c = ccc(cp);
    if (starter >= 0) {
      const adjacent = res.length - 1 === starter;
      if (adjacent || (lastCcc !== 0 && lastCcc < c)) {
        const s = res[starter];
        let composed;
        if (s >= LBase && s < LBase + LCount && cp >= VBase && cp < VBase + VCount) {
          composed = SBase + ((s - LBase) * VCount + (cp - VBase)) * TCount;
        } else if (isHangulSyllable(s) && (s - SBase) % TCount === 0 && cp > TBase && cp < TBase + TCount) {
          composed = s + (cp - TBase);
        } else composed = composeMap.get(`${s},${cp}`);
        if (composed !== undefined) { res[starter] = composed; continue; }
      }
    }
    if (c === 0) starter = res.length;
    lastCcc = c;
    res.push(cp);
  }
  return res;
}
const check = (list) => {
  const want = str(list).normalize('NFKC');
  const got = str(nfkc(list));
  if (want !== got) throw new Error(`mismatch for ${list.map((c) => c.toString(16)).join(' ')}: ${cps(want).map((c) => c.toString(16))} vs ${cps(got).map((c) => c.toString(16))}`);
};
for (const cp of all) check([cp]);
// 合成と並べ替えが絡む列: 全一次合成文字の分解に結合文字を足したもの
const sample = marks.filter((_, i) => i % 7 === 0);
for (const [a, b] of compose) {
  check([a, b]);
  for (const m of sample) { check([a, m, b]); check([a, b, m]); }
}
let seed = 42;
const rand = (n) => { seed = (Math.imul(seed, 1103515245) + 12345) >>> 0; return seed % n; };
const pool = [...marks, ...compose.map((c) => c[0]), ...compose.map((c) => c[1]), 0x1100, 0x1161, 0x11a8, 0xac00, 0x41, 0x3099, 0x309a, 0x30ab, 0xff76, 0xff9e];
for (let n = 0; n < 200000; n++) check(Array.from({ length: 1 + rand(6) }, () => pool[rand(pool.length)]));

const hex = (n) => `0x${n.toString(16)}`;
const lines = [];
lines.push(`// 生成物。native/tools/gen-js-nfkc.mjs (Node ${process.versions.node}, ICU ${process.versions.icu}, Unicode ${process.versions.unicode})`);
const flat = [];
lines.push('static constexpr Decomposition kDecompositions[] = {');
for (const [cp, to] of decomp) {
  lines.push(`  {${hex(cp)}, ${flat.length}, ${to.length}},`);
  flat.push(...to);
}
lines.push('};');
lines.push('static constexpr char32_t kDecompositionData[] = {');
for (let i = 0; i < flat.length; i += 12) lines.push(`  ${flat.slice(i, i + 12).map(hex).join(', ')},`);
lines.push('};');
lines.push('static constexpr CombiningRank kCombiningRanks[] = {');
for (const [cp, r] of [...ranks].sort((x, y) => x[0] - y[0])) lines.push(`  {${hex(cp)}, ${r}},`);
lines.push('};');
lines.push('static constexpr Composition kCompositions[] = {');
for (const [a, b, c] of compose) lines.push(`  {${hex(a)}, ${hex(b)}, ${hex(c)}},`);
lines.push('};');
process.stdout.write(lines.join('\n') + '\n');
