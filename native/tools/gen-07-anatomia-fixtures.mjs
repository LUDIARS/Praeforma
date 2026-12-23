// native/tests/areas/07_anatomia_tests.cpp が突き合わせる期待値を、Node 版の実装から作る。
//   node --import tsx native/tools/gen-07-anatomia-fixtures.mjs > native/tests/fixtures/07-anatomia.json
// (server の依存に tsx があるので、リポジトリの root で実行する)
import { suggestLayoutKind, toSceneProposals } from '../../server/src/lib/anatomia-scenes.ts';
import { domainDefinitionSchema } from '../../server/src/lib/domain-definition.ts';

const kinds = ['world', 'World', 'stage-2d', '2D map', 'field', 'levels', '3D', 'page', 'screen', 'title', 'bootstrap', '', 'ＭＡＰ', 'MAP', '2d', 'İ stage', 'route']
  .flatMap((kind) => ['static-code', 'route'].map((origin) => [kind, origin, suggestLayoutKind(kind, origin)]));

const anchor = { path: 'src/a.ts', startLine: 3, endLine: 40, detector: 'scene-class', reason: 'extends Scene' };
const scenePayloads = [
  { scenes: [] },
  { merged: [{ id: 'm', label: 'Merged' }] },
  { scenes: 'x', merged: [{ id: 'm' }] },
  { scenes: { 0: { id: 'x' } } },
  { nothing: true }, [], [{ id: 'x' }], 'text', 1, true, {},
  { scenes: [null] }, { scenes: [{ id: 'a' }, null] },
  { scenes: ['text', 3, true, [], {}, { id: '' }, { id: 5 }, { id: 'ok' }] },
  { stale: true, staleReasons: ['revision', 1, null, '', 'time'], scenes: [
    { id: 'title', label: 'タイトル', kind: 'screen', origin: 'static-code', tombstone: false, sourceAnchor: anchor, annotation: null },
    { id: 'title', label: '二度目' },
    { id: 'gone', label: 'Gone', tombstone: true },
    { id: 'gone', label: '消えた後に同じ id' },
    { id: 'kept', label: 'Kept', tombstone: 'true' },
    { id: 'reg-b', label: 'あ 登録済み', kind: 'world' },
    { id: 'reg-a', label: 'A 登録済み', kind: 'stage-2d' },
    { id: 'noted', label: 'Raw', annotation: { label: '注釈の名前', description: '説明' } },
    { id: 'empty-note', label: '', annotation: { label: '', description: '' } },
    { id: 'odd-note', label: 7, annotation: 'text' },
    { id: 'odd-kind', label: 'x', kind: '', origin: 3 },
  ] },
  { stale: 'true', staleReasons: 'x', scenes: [
    { id: 'no-path', sourceAnchor: { startLine: 1 } }, { id: 'empty-path', sourceAnchor: { path: '' } }, { id: 'text-anchor', sourceAnchor: 'src' },
    { id: 'false-anchor', sourceAnchor: false }, { id: 'list-anchor', sourceAnchor: ['path'] },
    { id: 'lines', sourceAnchor: { path: 'p', startLine: 3.9, endLine: -0.5, detector: 1, reason: null } },
    { id: 'big-lines', sourceAnchor: { path: 'p', startLine: 1e21, endLine: '5' } },
  ] },
  { scenes: ['戦闘', 'バトル', 'ばとる', 'はとる', 'パトル', 'B', 'b', 'a', 'A', 'á', 'z10', 'z9', '亜', '阿', '一', '_x', '-x', ' x', '10', '9', 'ｱ', 'ア', '😀', 'b']
    .map((label, i) => ({ id: `s${i}`, label })) },
];
const registered = { 'reg-a': 'layout-a', 'reg-b': 'layout-b' };
const scenes = scenePayloads.map((payload) => {
  try {
    return { payload, result: toSceneProposals(payload, new Map(Object.entries(registered))) };
  } catch (e) {
    // AppError は status を持つ。ほか (TypeError) は 500 になる
    return { payload, error: e.status ? { status: e.status, message: e.message } : { status: 500 } };
  }
});

const valid = { kind: 'core', value: '価値', sceneIds: ['a', 'b'], anatomiaDomain: null, expectedRevision: 0 };
const definitions = [
  valid,
  { ...valid, kind: 'business', value: '  前後の空白  ', sceneIds: [], anatomiaDomain: 'x'.repeat(120), expectedRevision: 2147483646 },
  { ...valid, value: '😀'.repeat(2000) }, { ...valid, value: `${'😀'.repeat(2000)}x` }, { ...valid, value: ' \u3000 ' },
  { ...valid, kind: 'other' }, { ...valid, kind: null }, { ...valid, kind: 1 },
  { ...valid, sceneIds: ['a', 'a'] }, { ...valid, sceneIds: ['', ''] }, { ...valid, sceneIds: ['a', 1] }, { ...valid, sceneIds: 'a' },
  { ...valid, sceneIds: Array.from({ length: 200 }, (_, i) => `s${i}`) }, { ...valid, sceneIds: Array.from({ length: 201 }, (_, i) => `s${i}`) },
  { ...valid, sceneIds: Array.from({ length: 201 }, () => 'same') },
  { ...valid, anatomiaDomain: '' }, { ...valid, anatomiaDomain: 'x'.repeat(121) }, { ...valid, anatomiaDomain: 5 },
  { ...valid, expectedRevision: -1 }, { ...valid, expectedRevision: 1.5 }, { ...valid, expectedRevision: 2147483647 }, { ...valid, expectedRevision: '0' },
  { ...valid, extra: 1 }, { ...valid, extra: 1, other: 2, sceneIds: ['a', 'a'] }, { ...valid, extra: 1, kind: 'other', sceneIds: ['a', 'a'] },
  {}, null, [], 'text',
].map((input) => {
  const parsed = domainDefinitionSchema.safeParse(input);
  return parsed.success ? { input, data: parsed.data } : { input, flatten: parsed.error.flatten() };
});

process.stdout.write(`${JSON.stringify({ kinds, registered, scenes, definitions })}\n`);
