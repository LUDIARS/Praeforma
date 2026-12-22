// native/tests/fixtures/live-review.json を Node 版の実装 (shared/live-review.ts と server/src/lib/revision-*.ts) から作る。
//   (cd server && node --import tsx ../native/tools/gen-live-review-fixtures.mjs > ../native/tests/fixtures/live-review.json)
// C++ の pf/live_review が同じ入力で同じ検査結果・題名・断片の本文・保存する payload・状態・シーンの位置を出すことを ctest で確かめる。
// 入力は JSON の文字列で持つ (C++ も同じ文字列を JSON.parse と同じ読み方で読む)。
import { pathToFileURL } from 'node:url';
import { join, resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = process.env.PF_REPO_ROOT ? resolve(process.env.PF_REPO_ROOT) : resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const load = (path) => import(pathToFileURL(join(root, path)).href);
const lr = await load('shared/live-review.ts');
const { buildRevisionTaskRecord } = await load('server/src/lib/revision-task-record.ts');
const { decodeSubmissionImages } = await load('server/src/lib/revision-task-images.ts');
const { planRevisionStatus } = await load('server/src/lib/revision-task-status.ts');
const { findLayoutLink, planLayoutApply, layoutTargetRect } = await load('server/src/lib/revision-layout-link.ts');
const { parseLayoutApplied } = await load('server/src/lib/revision-layout-applied.ts');

const PNG = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 1, 2]).toString('base64');
const JPEG = Buffer.from([0xff, 0xd8, 0xff, 0xe0, 0, 0x10, 0x4a]).toString('base64');
const WEBP = Buffer.from([...Buffer.from('RIFF'), 4, 0, 0, 0, ...Buffer.from('WEBP'), 0x56]).toString('base64');

const base = () => ({
  schema: 'pf-live-review/1',
  clientSubmissionId: '0b6f2a1e-4c3d-4e5f-8a9b-0c1d2e3f4a5b',
  createdAt: '2026-12-22T05:00:00.000Z',
  app: { name: 'AdventureCube', build: '1.4.0+abc123', platform: 'windows', engine: 'ergo' },
  shots: [{ id: 's1', scene: { layoutId: '01J000', frameId: 'f1', name: 'ホーム' },
    viewport: { width: 1920, height: 1080, scale: 1 }, frame: 12345, worldTime: 12.34, paused: true,
    image: { contentType: 'image/png', dataBase64: PNG } }],
  annotations: [
    { id: 'a1', shotId: 's1', kind: 'select', note: 'HP バーをもう少し左へ', rect: [120, 80, 2400, 300],
      target: { kind: 'ui', id: 'hud/hp_bar', path: 'hud/hp_bar', label: 'HP Bar', attrs: { b: 1, a: [1, 'x'] } } },
    { id: 'a2', shotId: 's1', kind: 'pen', note: 'ここの余白を詰める\n\n次の行', strokes: [[100, 200, 180, 260, 300, 240]] },
    { id: 'a3', shotId: 's1', kind: 'layout', note: 'HP バーを左上へ寄せる',
      target: { kind: 'ui', id: 'hud/hp_bar2', label: '  ', path: 'hud/p', attrs: { pfId: 'el_1' } },
      rect: [120, 80, 2400, 300], toRect: [60, 60, 2400, 300],
      host: { unit: 'px', from: [23.456, 9, 461, 32], to: [12.005, -6.5, 461, 32] } },
  ],
});
const edit = (fn) => { const v = base(); fn(v); return JSON.stringify(v); };

const submissions = [
  ['valid', JSON.stringify(base())],
  ['minimal', edit((v) => { v.app = { name: '  Spaced App  ', platform: 'web', engine: 'web' }; v.shots = [{ id: 's1', viewport: { width: 10, height: 10, scale: 0.5 } }]; v.annotations = [{ id: 'p', shotId: 's1', kind: 'pen', note: '', strokes: [[0, 0, 1, 1]] }]; })],
  ['blank scene name', edit((v) => { v.shots[0].scene = { name: '   ' }; delete v.app.build; })],
  ['select without target', edit((v) => { v.annotations = [{ id: 'x', shotId: 's1', kind: 'select', note: '  ', rect: [0, 0, 1, 1] }]; })],
  ['select label only', edit((v) => { v.annotations[0].target = { kind: 'dom', label: 'Only label' }; })],
  ['select path only', edit((v) => { v.annotations[0].target = { kind: 'dom', id: ' id ' }; })],
  ['layout no label no host', edit((v) => { v.annotations[2].target = { kind: 'actor' }; delete v.annotations[2].host; })],
  ['not json', '{"schema":'],
  ['null', 'null'],
  ['array', '[]'],
  ['string', '"x"'],
  ['empty object', '{}'],
  ['proto attrs', JSON.stringify(base()).replace('"attrs":{"b":1', '"attrs":{"__proto__":{"z":1},"b":1')],
  ['index keys', JSON.stringify(base()).replace('"attrs":{"b":1', '"attrs":{"10":1,"2":2,"b":1')],
  ['wrong schema', edit((v) => { v.schema = 'pf-live-review/2'; })],
  ['bad uuid', edit((v) => { v.clientSubmissionId = '0b6f2a1e-4c3d-3e5f-8a9b-0c1d2e3f4a5b'; })],
  ['upper uuid', edit((v) => { v.clientSubmissionId = '0B6F2A1E-4C3D-4E5F-BA9B-0C1D2E3F4A5B'; })],
  ...['2026-12-22T05:00:00+09:00', '2026-12-22T05:00Z', '2026-12-22T05:00:00.1234567Z', '2026-02-30T00:00:00Z', '2024-02-29T00:00:00Z',
    '2026-12-22T05:00:00+0900', '2026-12-22T05:00:00+09', '2026-12-22 05:00:00Z', '2026-12-22T24:00:00Z', '2026-12-22T05:00:60Z']
    .map((at) => [`createdAt ${at}`, edit((v) => { v.createdAt = at; })]),
  ['unknown keys', edit((v) => { v.extra = 1; v.app.x = 1; v.shots[0].y = 2; v.shots[0].scene.z = 3; v.annotations[0].w = 4; v.annotations[0].target.v = 5; })],
  ['app invalid', edit((v) => { v.app = { name: '   ', build: 'b'.repeat(129), platform: 'Windows', engine: 'godot' }; })],
  ['platform too long', edit((v) => { v.app.platform = 'a'.repeat(33); })],
  ['rect out of bounds', edit((v) => { v.annotations[0].rect = [9000, 0, 2000, 0]; })],
  ['rect bad items', edit((v) => { v.annotations[0].rect = [-1, 0.5, 10001, 1]; })],
  ['rect short', edit((v) => { v.annotations[0].rect = [1, 2, 3]; })],
  ['rect long', edit((v) => { v.annotations[0].rect = [1, 2, 3, 4, 5]; })],
  ['rect wrong type', edit((v) => { v.annotations[0].rect = 'x'; })],
  ['rect string item', edit((v) => { v.annotations[0].rect = [1, '2', 3, 4]; })],
  ['stroke odd', edit((v) => { v.annotations[1].strokes = [[1, 2, 3, 4, 5]]; })],
  ['stroke short', edit((v) => { v.annotations[1].strokes = [[1, 2]]; })],
  ['strokes empty', edit((v) => { v.annotations[1].strokes = []; })],
  ['strokes per annotation', edit((v) => { v.annotations[1].strokes = Array.from({ length: 33 }, () => [1, 2, 3, 4]); })],
  ['too many strokes', edit((v) => { v.annotations = Array.from({ length: 9 }, (_, i) => ({ id: `p${i}`, shotId: 's1', kind: 'pen', note: '', strokes: Array.from({ length: 30 }, () => [1, 2, 3, 4]) })); })],
  ['too many points', edit((v) => { v.annotations = Array.from({ length: 17 }, (_, i) => ({ id: `p${i}`, shotId: 's1', kind: 'pen', note: '', strokes: [Array.from({ length: 1024 }, (_, k) => k % 10)] })); })],
  ['note control', edit((v) => { v.annotations[0].note = 'a\tb'; v.annotations[1].note = 'x'.repeat(2001); })],
  ['note del', edit((v) => { v.annotations[0].note = 'a\u007f'; })],
  ['duplicate ids', edit((v) => { v.shots.push({ ...v.shots[0], image: undefined }); v.annotations[1].id = 'a1'; v.annotations[2].shotId = 'nope'; })],
  ['layout not moved', edit((v) => { v.annotations[2].toRect = [120, 80, 2400, 300]; })],
  ['duplicate layout target', edit((v) => { v.annotations.push({ ...v.annotations[2], id: 'a4' }); })],
  ['layout missing target', edit((v) => { delete v.annotations[2].target; })],
  ['layout null target', edit((v) => { v.annotations[2].target = null; })],
  ['layout host bad', edit((v) => { v.annotations[2].host = { unit: '', from: [1, 2, 3], to: [1, 2, 3, 4, 5], x: 1 }; })],
  ['layout host unit long', edit((v) => { v.annotations[2].host.unit = 'u'.repeat(33); })],
  ['target bad', edit((v) => { v.annotations[0].target = { kind: 'node', id: 'i'.repeat(513), attrs: [] }; })],
  ['attrs too large', edit((v) => { v.annotations[0].target.attrs = { text: 'あ'.repeat(700) }; })],
  ['attrs at limit', edit((v) => { v.annotations[0].target.attrs = { t: 'x'.repeat(2040) }; })],
  ['discriminator', edit((v) => { v.annotations[0].kind = 'circle'; v.annotations[1].kind = 3; })],
  ['kind missing', edit((v) => { delete v.annotations[0].kind; })],
  ['no shots', edit((v) => { v.shots = []; v.annotations = []; })],
  ['too many shots', edit((v) => { v.shots = Array.from({ length: 9 }, (_, i) => ({ id: `s${i === 0 ? 1 : i + 1}`, viewport: { width: 1, height: 1, scale: 1 } })); })],
  ['too many annotations', edit((v) => { v.annotations = Array.from({ length: 65 }, (_, i) => ({ id: `n${i}`, shotId: 's1', kind: 'select', note: '', rect: [0, 0, 1, 1] })); })],
  ['viewport bad', edit((v) => { v.shots[0].viewport = { width: 0, height: 32769, scale: 0 }; v.shots[0].frame = 1.5; v.shots[0].worldTime = -1; v.shots[0].paused = 'yes'; })],
  ['scene bad', edit((v) => { v.shots[0].scene = { layoutId: '', frameId: 'f'.repeat(129), name: 'n'.repeat(201) }; })],
  ['image bad base64', edit((v) => { v.shots[0].image = { contentType: 'image/gif', dataBase64: 'ab!' }; })],
  ['image bad length', edit((v) => { v.shots[0].image.dataBase64 = 'abcde'; })],
  ['image three pads', edit((v) => { v.shots[0].image.dataBase64 = 'ab==='; })],
  ['image jpeg', edit((v) => { v.shots[0].image = { contentType: 'image/jpeg', dataBase64: JPEG }; })],
  ['image webp', edit((v) => { v.shots[0].image = { contentType: 'image/webp', dataBase64: WEBP }; })],
  ['image signature mismatch', edit((v) => { v.shots[0].image = { contentType: 'image/jpeg', dataBase64: PNG }; })],
  ['image extra', edit((v) => { v.shots[0].image.extra = true; })],
  ['long notes', edit((v) => {
    v.annotations[0].note = '😀'.repeat(400);
    v.annotations[1].note = `\n  ${'x'.repeat(299)}  `;
    v.annotations[2].note = 'y'.repeat(2000);
  })],
  ['fragment overflow', edit((v) => {
    v.annotations = Array.from({ length: 64 }, (_, i) => ({ id: `n${i}`, shotId: 's1', kind: 'select', note: '長'.repeat(2000), rect: [0, 0, 1, 1],
      target: { kind: 'ui', label: `L${i}`, path: `p/${i}` } }));
  })],
];

function run(text) {
  let value;
  try { value = JSON.parse(text); } catch { return { json: false }; }
  const parsed = lr.liveReviewSubmissionSchema.safeParse(value);
  if (!parsed.success) return { json: true, success: false, flatten: parsed.error.flatten() };
  const record = buildRevisionTaskRecord(parsed.data, 'TASK01');
  let images;
  try {
    images = decodeSubmissionImages(parsed.data.shots).map((i) => ({ shotId: i.shotId, contentType: i.contentType, byteLength: i.byteLength }));
  } catch (e) { images = { error: e.message, detail: e.detail ?? null }; }
  return {
    json: true, success: true, data: parsed.data, title: record.title, appJson: record.appJson, payloadJson: record.payloadJson,
    fragment: record.fragmentContent, fragmentSmall: lr.revisionTaskFragmentContent(parsed.data, 'TASK01', 150),
    fragmentTiny: lr.revisionTaskFragmentContent(parsed.data, 'TASK01', 20), images,
  };
}

const statuses = [...lr.REVISION_TASK_STATUSES];
const status = [];
for (const from of statuses) {
  for (const resolvedAt of [null, 'R0']) {
    for (const to of [undefined, ...statuses]) {
      status.push({ from, resolvedAt, to: to ?? null, can: to === undefined ? null : lr.canTransitionRevisionTask(from, to),
        plan: planRevisionStatus({ status: from, resolvedAt }, to, 'NOW') });
    }
  }
}

const patchInputs = ['{"expectedRevision":1}', '{"expectedRevision":1,"status":"in_progress","assignee":"  me  ","resolutionNote":" n ","externalRef":null}',
  '{"expectedRevision":0}', '{"expectedRevision":1.5,"status":"done","assignee":3}', '{"assignee":null}', '{"expectedRevision":1,"x":1}',
  `{"expectedRevision":1,"assignee":"${'a'.repeat(129)}","externalRef":"${'e'.repeat(257)}","resolutionNote":"${'r'.repeat(4001)}"}`, 'null', '[]'];
const applyInputs = ['{"expectedRevision":1,"expectedSceneRevision":0}', '{"expectedRevision":0,"expectedSceneRevision":-1}', '{"expectedRevision":1}',
  '{"expectedRevision":1,"expectedSceneRevision":2,"z":1}', '{"expectedRevision":"1","expectedSceneRevision":1.5}', 'null'];
const schemaCase = (schema) => (text) => {
  const parsed = schema.safeParse(JSON.parse(text));
  return { text, success: parsed.success, data: parsed.success ? parsed.data : null, flatten: parsed.success ? null : parsed.error.flatten() };
};

// 「シーンに反映」: 保存されたシーンと、ショット・配置の指摘の組み合わせ
const frame = (id, extra = {}) => ({ id, name: id, description: '', states: [], x: 0, y: 0, width: 1280, height: 720, viewport: { width: 1280, height: 720 }, ...extra });
const element = (id, extra = {}) => ({ id, frame_id: 'f1', kind: 'box', label: id, x: 1, y: 2, width: 3, height: 4, sample_text: null, dynamic: null, follow: null, ...extra });
const sceneDoc = (elements, extra = {}) => ({ sources: [], canvas: { revision: 9, frames: [frame('f1'), frame('f2', { width: 100, height: 100 })], elements, transitions: [] }, ...extra });
const shotOf = (extra = {}) => ({ id: 's1', scene: { layoutId: 'L1', frameId: 'f1' }, viewport: { width: 1920, height: 1080, scale: 1 }, ...extra });
const itemOf = (extra = {}) => ({ id: 'a1', shotId: 's1', kind: 'layout', note: '', target: { kind: 'ui', id: 'hud/hp', attrs: {} },
  rect: [0, 0, 100, 100], toRect: [125, 4999, 3333, 50], ...extra });
const linked = (id = 'hud/hp') => ({ enabled: true, source: id, update_condition: null });
const layout = [
  ['by source', shotOf(), itemOf(), sceneDoc([element('e0'), element('e1', { dynamic: linked() }), element('e2', { frame_id: 'f2', dynamic: linked() })])],
  ['two by source', shotOf(), itemOf(), sceneDoc([element('e1', { dynamic: linked() }), element('e2', { dynamic: linked() })])],
  ['by pfId', shotOf(), itemOf({ target: { kind: 'ui', id: 'other', attrs: { pfId: 'e0' } } }), sceneDoc([element('e0', { x: 5 }), element('e1')])],
  ['pfId without target id', shotOf(), itemOf({ target: { kind: 'dom', attrs: { pfId: 'e1' } } }), sceneDoc([element('e1', { dynamic: linked('x') })])],
  ['pfId not string', shotOf(), itemOf({ target: { kind: 'dom', attrs: { pfId: 1 } } }), sceneDoc([element('e1')])],
  ['no element', shotOf(), itemOf({ target: { kind: 'ui', id: 'none' } }), sceneDoc([element('e1')])],
  ['transformed', shotOf(), itemOf(), sceneDoc([element('e1', { dynamic: linked(), rotation: null })])],
  ['no frame', shotOf({ scene: { layoutId: 'L1', frameId: 'zz' } }), itemOf(), sceneDoc([element('e1', { dynamic: linked() })])],
  ['no frame id', shotOf({ scene: { layoutId: 'L1' } }), itemOf(), sceneDoc([element('e1', { dynamic: linked() })])],
  ['other layout', shotOf({ scene: { layoutId: 'L2', frameId: 'f1' } }), itemOf(), sceneDoc([element('e1', { dynamic: linked() })])],
  ['no scene', shotOf(), itemOf(), null],
  ['aspect mismatch', shotOf({ viewport: { width: 1000, height: 1000, scale: 1 } }), itemOf(), sceneDoc([element('e1', { dynamic: linked() })])],
  ['aspect within 1%', shotOf({ viewport: { width: 1290, height: 720, scale: 1 } }), itemOf(), sceneDoc([element('e1', { dynamic: linked() })])],
  ['frame f2 square', shotOf({ scene: { layoutId: 'L1', frameId: 'f2' }, viewport: { width: 50, height: 50, scale: 2 } }),
    itemOf({ toRect: [5, 5, 9995, 15] }), sceneDoc([element('e1', { frame_id: 'f2', dynamic: linked() })])],
  ['web and layers kept', shotOf(), itemOf(), sceneDoc([element('e1', { dynamic: linked() })], {
    web: { version: 1, variants: [{ frameId: 'f1', nodes: [] }], styles: [] }, layers: [{ id: 'ly', frameId: 'f1', layoutId: 'L9', layoutFrameId: 'x' }] })],
  ['null web dropped', shotOf(), itemOf(), sceneDoc([element('e1', { dynamic: linked() })], { web: null, layers: [] })],
  ['invalid stored scene', shotOf(), itemOf(), sceneDoc([element('e1', { dynamic: linked(), label: '' })])],
  ['element missing size keys', shotOf(), itemOf(), sceneDoc([(() => { const e = element('e1', { dynamic: linked() }); delete e.width; delete e.x; return e; })()])],
].map(([label, shot, item, doc]) => {
  const scene = doc ? { layoutId: 'L1', revision: 9, document: doc } : null;
  const link = findLayoutLink(shot, item, scene);
  const plan = planLayoutApply(shot, item, scene);
  return { label, shot, item, document: doc, link: link.ok ? { ok: true, frameId: link.frame.id, elementId: link.element.id } : link,
    rect: layoutTargetRect(item.toRect, (doc?.canvas.frames ?? []).find((f) => f.id === shot.scene?.frameId) ?? { width: 1280, height: 720 }),
    plan: plan.ok ? { ok: true, document: plan.document, elementId: plan.elementId, frameId: plan.frameId } : plan };
});

const applied = ['[]', 'not json', '{}', '[{"annotationId":"a","sceneRevision":1,"appliedAt":"t","appliedBy":"u","x":1},{"annotationId":1},null,"s",[],{"annotationId":"b","sceneRevision":"1","appliedAt":"t","appliedBy":"u"}]']
  .map((text) => ({ text, entries: parseLayoutApplied(text) }));

process.stdout.write(`${JSON.stringify({
  submissions: submissions.map(([label, text]) => ({ label, text, ...run(text) })),
  status,
  patch: patchInputs.map(schemaCase(lr.revisionTaskPatchSchema)),
  apply: applyInputs.map(schemaCase(lr.layoutApplyRequestSchema)),
  layout,
  applied,
}, null, 1)}\n`);
