// native/tests/fixtures/03-concept-sheets.json を Node 版の実装 (shared/concept-sheet-html.ts と server/src/lib/concept-sheet-*.ts) から作る。
//   (cd server && node --import tsx ../native/tools/gen-03-concept-sheets-fixtures.mjs > ../native/tests/fixtures/03-concept-sheets.json)
// C++ の areas/a03_concept_sheets が同じ入力で同じ判定・依頼文・digest を出すことを ctest で確かめる。題材は架空の企画「ひかりの庭」。
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

process.env.PRAEFORMA_LOCAL_MODE = '1';
const root = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const load = (path) => import(pathToFileURL(join(root, path)).href);
const { designHtmlIssues, sheetShowsText } = await load('shared/concept-sheet-html.ts');
const { defaultCandidateVisualIds } = await load('shared/project-visual.ts');
const { checkConceptSheetOutput } = await load('server/src/lib/concept-sheet-design-check.ts');
const { buildConceptSheetPrompt, CONCEPT_SHEET_OUTPUT_SCHEMA } = await load('server/src/lib/concept-sheet-prompt.ts');
const { decodeSceneImage, imagesDigest } = await load('server/src/lib/concept-sheet-input.ts');

// 再現できる乱数 (mulberry32)
let seed = 20261223;
const random = () => {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const pick = (list) => list[Math.floor(random() * list.length)];
const mix = (tokens, max) => Array.from({ length: 1 + Math.floor(random() * max) }, () => pick(tokens)).join('');

// 境目になる文字: JS の空白、ASCII の外で大小が ASCII に重なる文字 (ſ K)、語の文字と全角
const SPACES = [' ', '\t', '\n', '\r', '\v', '\f', '\u00a0', '\u1680', '\u2003', '\u2028', '\u3000', '\ufeff', '\u202f'];
const NOT_SPACES = ['\u0085', '\u180e', '\u200b', '\u2060', '\u001f'];
const EDGE = [...SPACES, ...NOT_SPACES, 'ſ', '\u212a', '_', '-', '0', 'z', 'あ', '😀', '/', '>', '<', '"', "'", '=', ':', '.', '+'];
const doc = (body) => `<!doctype html><html lang="ja"><body>${body}</body></html>`;

const htmls = [
  doc('<h1>ひかりの庭</h1><img src="{{IMAGE_0}}">'), '', '<html>', '</html>', '<html', '<html/></html>', '<HTML\n></HTML>', '<htmlx></html>', '<html\u3000></html>', '<html></html >',
  doc('{{IMAGE_1}}{{IMAGE_2}}{{IMAGE_2}}'), doc('{{IMAGE_00}}{{IMAGE_01}}{{IMAGE_002}}'), doc('{{IMAGE_}}{{IMAGE_x}}{{IMAGE_1}{{IMAGE_9}}'), doc('{{image_9}}'), doc('{{{{IMAGE_5}}}}'),
  doc('{{IMAGE_99999999999999999999999999}}'), doc('{{IMAGE_00000000000000000000001}}'), doc('{{IMAGE_１}}'),
  ...['script', 'SCRIPT', 'iframe', 'frame', 'frameset', 'object', 'embed', 'form', 'input', 'button', 'textarea', 'select', 'link', 'meta', 'base', 'audio', 'video', 'source', 'track', 'portal', 'Portal', 'format', 'main', 'metadata']
    .flatMap((name) => ['', ' ', 'x', '_', '-', '1', 'あ', 'ſ', '>'].map((after) => doc(`<${name}${after}`))),
  ...['<ſcript>', '<lin\u212a>', 'java\u017fcript:', '@ımport', '@İmport', '@IMPORT', 'VbScript:', 'javascript :', 'JAVASCRIPT:'].map(doc),
  ...EDGE.flatMap((c) => [doc(`<img${c}onload=1>`), doc(`<img onload${c}=1>`), doc(`<img on${c}load=1>`), doc(`<img src${c}=x:y>`), doc(`<img src=${c}x:y>`),
    doc(`<img src="${c}//e">`), doc(`<img src=x${c}y:z>`), doc(`url(${c}//e)`), doc(`url(x${c}:)`), doc(`url${c}(//e)`), doc(`url("${c}data:x")`)]),
  ...['src', 'srcset', 'href', 'poster', 'action', 'HREF', 'data-src', 'srcs', 'xhref'].flatMap((name) =>
    ['="a.png"', "='http://e'", '=//e', '= "//e"', '="/e"', '="#a"', '="a b:c"', '="1a:b"', '="a1+.-:b"', '=""', '="\'x:y', '=', ' = \n data:x', '==x:'].map((value) => doc(`<a ${name}${value}`))),
];
const HTML_TOKENS = ['<', '>', '</', 'html', '<html', '</html>', '<style', '</style>', 'script', 'form', 'meta', 'on', 'onclick', 'src', 'srcset', 'href', 'url(', '=', '"', "'", ':', '//', '{{IMAGE_', '0', '1', '7', '}}', '@import', 'javascript:',
  'a', 'Z', '&amp;', '&lt;', '&#39;', 'ſ', ...SPACES.slice(0, 8), 'あ'];
for (let i = 0; i < 700; i += 1) htmls.push(mix(HTML_TOKENS, 14));

const COPY = '光を集めて、 庭を咲かせよう！';
const shows = [
  [doc(COPY), COPY], [doc('光を集めて、<br>庭を\u3000咲か\nせよう！'), COPY], [doc('光を集めて、庭を咲かせる！'), COPY], ['', ''], ['x', ' \u3000\ufeff'], ['', 'x'],
  [`<style>${COPY}</style>`, COPY], [`<STYLE a>${COPY}</Style>`, COPY], [`<styleX>${COPY}</style>`, COPY], [`<style>a</style>${COPY}<style>`, COPY], [`<style>${COPY}`, COPY],
  [`<style>a</style ><p>${COPY}</style>`, COPY], [`<style\u3000>x</style>a`, 'a'], [`<styleſ>x</style>a`, 'xa'], [`<p title="${COPY}">`, COPY], [`<p ${COPY}`, COPY], ['a<b>c<d', 'ac<d'], ['a>b<c>d', 'a>bd'],
  ['&amp;lt;', '&lt;'], ['&amp;lt;', '<'], ['&lt;b&gt;&quot;&#39;&amp;', '<b>"\'&'], ['&am&nbsp;p;', '&amp;'], ['&am&nbsp;p;', '&am p;'], ['&#160;a&#160;b', 'ab'], ['&NBSP;', '&NBSP;'], ['&NBSP;', ''],
  ['&l<b>t;', '<'], ['&amp;amp;', '&amp;'], ['&&nbsp;lt;', '&lt;'], ['&#38;', '&'], ['a\u0085b', 'ab'], ['a\u200bb', 'ab'], ['a\u180eb', 'ab'], ['a\u2028b', 'ab'], ['😀😁', '😁'], ['ＡＢ', 'AB'],
];
const TEXT_TOKENS = ['<', '>', '<style', '</style>', '<b>', '</b>', '&', '&amp;', '&lt;', '&gt;', '&quot;', '&nbsp;', '&#160;', '&#39;', 'lt;', 'amp;', '光', '庭', 'a', ';', ' ', '\u3000', '\n', '\u200b'];
for (let i = 0; i < 700; i += 1) shows.push([mix(TEXT_TOKENS, 12), mix(['光', '庭', 'a', '<', '&', ';', 'lt;', ' ', '>', '"', "'", '\u200b'], 3)]);

const LABEL = '庭の画面';
const sheet = (copy = COPY, label = LABEL) => doc(`<h1>${copy}</h1><p>現在の画面：${label}</p><img src="{{IMAGE_0}}">`);
const output = (over = {}) => ({ title: 'ひかりの庭', catchcopy: COPY, concept: '庭を育てる手触り', scene: { index: 0, label: '別の名前', reason: ' いちばん伝わる ' }, sections: ['ポイント', ' 体験 '], html: sheet(), error: '', ...over });
const raw = (over) => JSON.stringify(output(over));
const without = (key) => { const v = output(); delete v[key]; return JSON.stringify(v); };
const labels = [LABEL, '夜の庭'];
const checks = [
  [raw(), labels, COPY], [`\ufeff \n${raw()}\n`, labels, COPY], [`\`\`\`json\n${raw()}\n\`\`\``, labels, COPY], ['', labels, COPY], ['null', labels, COPY], ['[]', labels, COPY], ['"x"', labels, COPY], ['{}', labels, COPY],
  [raw(), labels, ''], [raw({ catchcopy: '' }), labels, ''], [raw({ catchcopy: '   ' }), labels, ''], [raw({ catchcopy: '別の文言', html: sheet('別の文言') }), labels, COPY], [raw({ catchcopy: '別の文言', html: sheet('別の文言') }), labels, ''],
  [raw({ catchcopy: '光を集めて、庭を咲かせよう！' }), labels, COPY], [raw({ html: sheet(COPY, '別の画面') }), labels, COPY], [raw({ html: 'x' }), labels, COPY], [raw({ html: '' }), labels, COPY],
  [raw({ scene: { index: 1, label: '', reason: '' } }), labels, COPY], [raw({ scene: { index: 1, label: '', reason: '' }, html: sheet(COPY, '夜の庭') }), labels, COPY], [raw({ scene: { index: 2, label: '', reason: '' } }), labels, COPY],
  [raw({ scene: { index: 1e21, label: '', reason: '' } }), labels, COPY], [raw({ scene: { index: -1, label: '', reason: '' } }), labels, COPY], [raw({ scene: { index: 0.5, label: '', reason: '' } }), labels, COPY], [raw({ scene: { index: '0', label: 1 } }), labels, COPY],
  [raw({ scene: null }), labels, COPY], [raw({ scene: [] }), labels, COPY], [raw({ scene: { index: 0, label: '', reason: 'あ'.repeat(301) } }), labels, COPY], [raw({ scene: { index: 3, label: '', reason: '' } }), [], COPY],
  [raw({ title: '' }), labels, COPY], [raw({ title: ' ', concept: ' ' }), labels, COPY], [raw({ title: 'あ'.repeat(60) }), labels, COPY], [raw({ title: 'あ'.repeat(61), concept: 'い'.repeat(301), catchcopy: 'う'.repeat(81) }), labels, COPY],
  [raw({ title: '😀'.repeat(30) }), labels, COPY], [raw({ title: '😀'.repeat(31) }), labels, COPY], [raw({ title: ` ${'あ'.repeat(60)}\u3000` }), labels, COPY],
  [raw({ sections: [] }), labels, COPY], [raw({ sections: [''] }), labels, COPY], [raw({ sections: ['a', ' ', 3, 'あ'.repeat(31)] }), labels, COPY], [raw({ sections: Array(10).fill('a') }), labels, COPY], [raw({ sections: Array(11).fill('') }), labels, COPY], [raw({ sections: 'a' }), labels, COPY],
  [raw({ error: 'ゴールが空' }), labels, COPY], [raw({ error: ' \u3000' }), labels, COPY], [raw({ error: 'え'.repeat(300) }), labels, COPY], [raw({ error: 'え'.repeat(301) }), labels, COPY], [raw({ error: null }), labels, COPY], [raw({ error: '足りない', title: '', html: '' }), labels, COPY],
  [raw({ extra: 1 }), labels, COPY], [raw({ html: `<script>${sheet()}{{IMAGE_2}}{{IMAGE_10}} onclick =1` }), labels, COPY], [raw({ html: sheet().replace('IMAGE_0', 'IMAGE_1') }), labels, COPY], [raw({ title: null, html: 5 }), labels, COPY],
  ...['title', 'catchcopy', 'concept', 'scene', 'sections', 'html', 'error'].map((key) => [without(key), labels, COPY]),
  [raw(), [' ', LABEL], COPY], [raw({ html: sheet(COPY, 'a&amp;b') }), ['a&b'], COPY], [`${raw()}}`, labels, COPY], [raw().replace('"title"', '"title":"前","title"'), labels, COPY],
];

const material = (over = {}) => ({ projectName: 'ひかりの庭 "試作"', catchcopy: { text: COPY, origin: 'human' },
  ux: { target: '庭が好きな人', experience: '光を\n集める', story: '\t朝', emotions: '\u0001わくわく\u2028', design: '', goal: '庭が育つ \\ 😀' },
  cores: [{ name: '光', value: '集める' }, { name: '花', value: '' }], planningConstraints: [{ title: '1 回は 5 分', detail: '' }],
  specs: [{ title: '光で咲く', category: 'behavior', status: 'approved' }], revision: 3, digest: 'd', specDigest: 's', ...over });
const scene = (label, kind, note, featured) => ({ label, kind, note, featured });
const previous = { html: '<html>前</html>', scene: { index: 0, label: LABEL, reason: '' }, title: '前の題', sections: ['a'], concept: '', catchcopy: COPY };
const prompts = [
  { skill: '規則\n', material: material(), scenes: [scene(LABEL, 'screenshot', '光が\n\n集まる\u3000\u3000瞬間', true)], instructions: '', previous: null, mode: 'manual', repair: null },
  { skill: '規則', material: material({ catchcopy: { text: '', origin: '' }, cores: [], planningConstraints: [], specs: [] }), scenes: [scene('a', 'key_visual', '', false), scene('b', 'concept_art', ' x ', false), scene('c', 'unknown', '', false), scene('d', 'unknown', '', true)],
    instructions: '明るく', previous, mode: 'manual', repair: null },
  { skill: '', material: material(), scenes: [scene(LABEL, 'screenshot', '', false)], instructions: '', previous, mode: 'auto', repair: { issues: ['一つ目', '二つ目'], html: '<html>直す</html>' } },
  { skill: 's', material: material(), scenes: [scene(LABEL, 'screenshot', '', false)], instructions: '', previous: null, mode: 'manual', repair: { issues: ['指定の JSON だけを返す'], html: '' } },
].map((input) => ({ input, prompt: buildConceptSheetPrompt(input) }));

const at = (n) => `2026-09-2${n}T00:00:00.000Z`;
const visual = (id, kind, featured, createdAt) => ({ id, kind, featured, createdAt });
const visualSets = [
  [], [visual('01B', 'screenshot', false, at(1))], [visual('01B', 'screenshot', true, at(1)), visual('01A', 'key_visual', false, at(2)), visual('01C', 'concept_art', false, at(3))],
  [visual('01B', 'key_visual', true, at(1)), visual('01A', 'key_visual', false, at(1)), visual('01D', 'concept_art', true, at(5)), visual('01C', 'concept_art', false, at(4))],
  Array.from({ length: 9 }, (_, i) => visual(`01${i}`, ['key_visual', 'concept_art', 'screenshot'][i % 3], i % 4 === 0, at(i % 3))),
];
const url = (type, bytes) => `data:image/${type};base64,${Buffer.from(bytes).toString('base64')}`;
const PNG = [0x89, 0x50, 0x4e, 0x47];
const images = [url('png', PNG), url('png', [...PNG, 1, 2]), url('png', PNG.slice(0, 3)), url('jpeg', PNG), url('jpeg', [0xff, 0xd8, 0xff]), url('webp', Buffer.from('RIFFxxxxWEBP')), url('webp', Buffer.from('RIFFxxxxWEB')), url('gif', PNG),
  `${url('png', [...PNG, 1])}=`, `${url('png', PNG)}\n`, 'data:image/png;base64,', 'data:image/png;base64,=', 'data:image/png;base64,A', '', url('png', PNG).toUpperCase(), 'data:image/png;base64,iVBO-_=='];
const attempt = (fn) => { try { return fn(); } catch (e) { return { error: e.message, status: e.status }; } };

process.stdout.write(`${JSON.stringify({
  html: htmls.map((html) => ({ html, issues: designHtmlIssues(html, 2) })),
  shows: shows.map(([html, text]) => ({ html, text, shown: sheetShowsText(html, text) })),
  checks: checks.map(([text, imageLabels, catchcopy]) => ({ text, imageLabels, catchcopy, result: checkConceptSheetOutput(text, { imageLabels, catchcopy }) })),
  prompts, outputSchema: JSON.stringify(CONCEPT_SHEET_OUTPUT_SCHEMA),
  candidates: visualSets.map((visuals) => ({ visuals, ids: defaultCandidateVisualIds(visuals) })),
  images: images.map((dataUrl) => ({ dataUrl, result: attempt(() => { const { image, bytes } = decodeSceneImage('a', dataUrl); return { mimeType: image.mimeType, digest: image.digest, size: bytes.byteLength }; }) })),
  imagesDigest: imagesDigest([{ label: '庭の"画面"', digest: 'd1' }, { label: 'b', digest: 'd2' }]),
}, null, 1)}\n`);
