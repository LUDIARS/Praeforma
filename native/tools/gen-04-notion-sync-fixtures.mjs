// native/tests/fixtures/04-notion-sync.json を Node 版の実装 (server/src/lib/notion-*.ts) から作る。
//   (cd server && node --import tsx ../native/tools/gen-04-notion-sync-fixtures.mjs > ../native/tests/fixtures/04-notion-sync.json)
// C++ の areas/a04_notion_sync が同じ入力で同じ値を出すことを ctest で確かめる。
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const load = (path) => import(pathToFileURL(join(root, 'server/src/lib', path)).href);
const { classifyNotionFailure } = await load('notion-http.ts');
const { planNotionCreate } = await load('notion-delivery-plan.ts');
const { classifyNotionFragment } = await load('notion-fragment-input.ts');
const { notionSettingsInput } = await load('notion-board.ts');
const { notionIntervalMs } = await load('notion-sync.ts');
const { isPfSource } = await load('notion-import-content.ts');
const content = await load('notion-publication-content.ts');
const { sprintStage } = await import(pathToFileURL(join(root, 'shared/spec-sprints.ts')).href);

const attempt = (fn) => { try { return fn(); } catch { return null; } };
const now = 1764374400123;
const PUBLIC = 'https://pf.example.test';

const failures = [];
for (const status of [null, 300, 304, 400, 401, 404, 408, 409, 429, 499, 500, 503, 599]) {
  for (const retryAfter of status === 429 ? [null, '', '0', '-3', '1', '10', ' 7 ', '1.2345', '0.2', '0x10', '1e400', 'Infinity', 'Wed, 21 Oct 2026 07:28:00 GMT', '1, 2'] : [null, '5']) {
    const failure = classifyNotionFailure(status, retryAfter, now);
    failures.push({ status, retryAfter, now, failure: failure.kind === 'rate_limited' ? { ...failure, iso: new Date(failure.retryAt).toISOString() } : failure });
  }
}

const plans = [];
for (const uncertain of [false, true]) for (const matches of [[], ['a'], ['a', 'a'], ['a', 'b'], ['b', 'a', 'b']]) plans.push({ uncertain, matches, plan: planNotionCreate(uncertain, matches) });

const fragments = [];
const page = { id: '00000000-0000-4000-8000-000000000001', editedAt: '2026-11-29T00:00:00.000Z' };
for (const isPf of [false, true]) for (const existing of [null, 'e']) for (const text of ['', ' \u3000\ufeff\n', '本文', ' 本文'])
  for (const previous of [null, { id: 'p', content: '本文' }]) fragments.push({ page, isPf, content: text, previous, existing, decision: classifyNotionFragment({ ...page, isPf }, text, previous, existing) });

const id = '12345678-1234-4000-8000-123456789abc';
const settings = [
  { dataSourceId: id, team: 'A', autoSync: true }, { dataSourceId: id.toUpperCase(), team: 'A', autoSync: false },
  { dataSourceId: id.replaceAll('-', ''), team: ' A\u3000', autoSync: false }, { dataSourceId: `\n collection://${id} `, team: 'A', autoSync: false },
  { dataSourceId: `collection:// ${id}`, team: 'A', autoSync: false }, { dataSourceId: `collection://collection://${id}`, team: 'A', autoSync: false },
  { dataSourceId: `${id}0`, team: 'A', autoSync: false }, { dataSourceId: id.replace('-', ''), team: 'A', autoSync: false }, { dataSourceId: `${id.slice(0, -1)}g`, team: 'A', autoSync: false },
  { dataSourceId: '１'.repeat(32), team: 'A', autoSync: false }, { dataSourceId: 1, team: 'A', autoSync: false }, { dataSourceId: id, team: '', autoSync: false },
  { dataSourceId: id, team: '😀'.repeat(50), autoSync: false }, { dataSourceId: id, team: '😀'.repeat(51), autoSync: false }, { dataSourceId: id, team: 'A' },
  { dataSourceId: id, team: 'A', autoSync: 'true' }, { dataSourceId: id, team: 'A', autoSync: true, x: 1 }, null, [], 'x',
].map((input) => { const r = notionSettingsInput.safeParse(input); return { input, output: r.success ? r.data : null }; });

const intervals = [null, '', '0', '00', '1', '060', '2147483', '2147484', '-1', '1.5', ' 1', '1 ', '1e3', 'x', '１', '9'.repeat(400), '0'.repeat(400)]
  .map((value) => ({ value, ms: attempt(() => notionIntervalMs(value ?? undefined)) }));

const splits = ['', 'a', 'ab', 'abc', 'abcd', '😀', 'a😀', 'ab😀c', 'a😀😀b', '漢字かな交じり文', '😀😀😀'].flatMap((text) => [2, 3, 4].map((size) => ({ text, size, parts: content.splitText(text, size) })));

const sources = ['', 'x', `${PUBLIC}/projects/p?pfEntity=spec:s1`, `${PUBLIC}/projects/p?pfEntity=sprint%3At1#x`, `${PUBLIC}/projects/p?tab=x&pfEntity=spec%3A`, `${PUBLIC}/projects/p?pfEntity=spec%3A%0Ax`,
  `${PUBLIC}/projects/p?pfEntity=spec%3A%E2%80%A8`, `${PUBLIC}/projects/p?pfEntity=spec%3Ax%0A`, `${PUBLIC}/projects/p?pfEntity=specs%3Ax`, `${PUBLIC}/projects/p?pfEntity=x&pfEntity=spec%3As1`,
  `${PUBLIC}/projects/p?pfEntity=spec%3As1&pfEntity=x`, `${PUBLIC}/projects/p#?pfEntity=spec%3As1`, `${PUBLIC}/projects?pfEntity=spec%3As1`, `${PUBLIC}/projects/?pfEntity=spec%3As1`,
  `${PUBLIC}/x/../projects/p?pfEntity=spec%3As1`, `${PUBLIC}/projects/../x?pfEntity=spec%3As1`, `${PUBLIC}:443/projects/p?pfEntity=spec%3As1`, `${PUBLIC}:8443/projects/p?pfEntity=spec%3As1`,
  'http://pf.example.test/projects/p?pfEntity=spec%3As1', 'HTTPS://PF.Example.TEST/projects/p?pfEntity=spec%3As1', ` ${PUBLIC}/projects/p?pfEntity=spec%3As1\n`, 'https:\\\\pf.example.test\\projects\\p?pfEntity=spec%3As1',
  'https:pf.example.test/projects/p?pfEntity=spec%3As1', 'https://user:pw@pf.example.test/projects/p?pfEntity=spec%3As1', 'https://pf.example.test@evil.example/projects/p?pfEntity=spec%3As1',
  'https://pf.example.test.evil.example/projects/p?pfEntity=spec%3As1', `${PUBLIC}/Projects/p?pfEntity=spec%3As1`, 'ftp://pf.example.test/projects/p?pfEntity=spec%3As1', '//pf.example.test/projects/p?pfEntity=spec%3As1',
  `${PUBLIC}/projects/p?pfEntity=spec%zz`, `${PUBLIC}/projects/p?pfEntity=spec%3A+`, `${PUBLIC}/projects/p?pf%45ntity=spec%3As1`, `${PUBLIC}?pfEntity=spec%3As1`, 'https:///pf.example.test/projects/p?pfEntity=spec%3As1',
].map((source) => ({ source, own: isPfSource(source, new URL(PUBLIC)) }));

const spec = { id: "s'1~()!*", code: 'S 1+あ&=%/?#', title: '題名'.repeat(600), description: '', version: 3, projectVersion: '1.2.3', status: 'draft', acceptance: ['[manual] x\ny'], measurements: [], contracts: ['契約 c'], implementation: ['unverified'] };
const counts = (total, implemented, unimplemented, unverified, reconstructed, pendingNotImplemented) => ({ total, implemented, unimplemented, unverified, reconstructed, pendingNotImplemented });
const sprints = [counts(0, 0, 0, 0, 0, 0), counts(3, 1, 1, 1, 0, 2), counts(2, 2, 0, 0, 1, 0), counts(2, 0, 1, 1, 2, 0)]
  .map((c, i) => ({ id: `t${i}`, projectId: 'プロジェクト/1', title: i ? '計画' : '', goal: i % 2 ? '目標' : '', counts: c, stage: sprintStage(c) }));
const publications = {
  specs: [spec, { ...spec, description: '説明', implementation: [], id: 's2' }].map((item) => ({ spec: item, payload: JSON.stringify(content.specPublication(new URL(`${PUBLIC}/base/`), "p '1", item)) })),
  sprints: sprints.map((sprint) => ({ sprint, payload: JSON.stringify(content.sprintPublication(new URL(PUBLIC), sprint)) })),
};
const publication = { title: '題', sourceUrl: 'https://x.example/', body: '' };
const properties = [undefined, null, {}, { multi_select: null }, { multi_select: [] }, { multi_select: [{ id: 'a', name: '機能' }, { name: '急ぎ' }] }, { multi_select: [{ id: 'a', name: '設計' }] }, { multi_select: 'x' }]
  .flatMap((tags) => [null, 'T'].map((team) => ({ ...(tags === undefined ? {} : { tags }), team, json: attempt(() => JSON.stringify(content.notionPageProperties(publication, team, tags))) })));

const dates = ['2026-11-29T00:00:00.000Z', '2026-11-29T00:00:00Z', '2026-11-29T09:00:00.5+09:00', '2026-11-29T00:00Z', '2026-11-29', '2026-11', '2026', '2026-02-31T00:00:00Z', '2024-02-29T23:59:59.9999Z',
  '2026-13-01T00:00:00Z', '2026-00-01T00:00:00Z', '2026-01-32T00:00:00Z', '2026-01-01T24:00:00Z', '2026-01-01T24:00:01Z', '2026-01-01T25:00:00Z', '2026-01-01T00:60:00Z', '+275760-09-13T00:00:00.000Z',
  '+275760-09-13T00:00:00.001Z', '-000001-01-01T00:00:00Z', '-000000-01-01T00:00:00Z', '0000-01-01T00:00:00Z', '-271821-04-20T00:00:00.000Z', '1969-12-31T23:59:59.999Z', '', 'x', '2026-11-29T00:00:00.Z']
  .map((value) => { const ms = Date.parse(value); return { value, ms: Number.isNaN(ms) ? null : ms, iso: Number.isNaN(ms) ? null : new Date(ms).toISOString() }; });

process.stdout.write(`${JSON.stringify({ failures, plans, fragments, settings, intervals, splits, sources, publications, properties, dates }, null, 1)}\n`);
