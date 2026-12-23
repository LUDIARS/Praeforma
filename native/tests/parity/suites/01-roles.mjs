// 担当01: 移し済みの全経路 (server/src/lib/native-routes/core.ts と 01-auth-projects.ts) の認証と role を、複数人モードで Node 版と比べる。
//   01-roles-matrix  1 経路ずつ、token 無し・メンバー外・6 つの役割で送る。書き込みは本文を {} にして、通った後の検査の順番も見る
//   01-roles-actors  実際に書けた行の利用者の列 (created_by など) と audit_log が、token の人になっているか
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { send as sendTo } from '../lib.mjs';
import { fakeCli, fakeUpstream, replyJson } from '../kit.mjs';
import { NATIVE_AREAS } from '../../../../server/src/lib/native-routes/index.ts';

const ROLES = ['owner', 'planner', 'designer', 'programmer', 'reviewer', 'viewer'];
const OWNER = ['owner'];
const EDIT = ['owner', 'planner'];
const DESIGN = [...EDIT, 'designer'];
const BUILD = [...DESIGN, 'programmer'];
const WRITE = [...BUILD, 'reviewer'];
const REVIEW = [...EDIT, 'reviewer'];

// [メソッド, /api/projects/:pid の後ろ, 通る役割, 通ったときの status]。:名前 は下ごしらえした id
const MATRIX = [
  ['GET', '', ROLES, 200],
  ['PATCH', '', OWNER, 200],
  ['GET', '/members', ROLES, 200],
  ['POST', '/members', OWNER, 400],
  ['PATCH', '/members/none', OWNER, 400],
  ['DELETE', '/members/none', OWNER, 404],
  ['GET', '/domains', ROLES, 200],
  ['GET', '/domains/:domain', ROLES, 200],
  ['POST', '/domains', EDIT, 400],
  ['PATCH', '/domains/none', EDIT, 404],
  ['DELETE', '/domains/none', EDIT, 200],
  ['GET', '/objects', ROLES, 200],
  ['GET', '/objects/none', ROLES, 404],
  ['POST', '/objects', EDIT, 400],
  ['PATCH', '/objects/none', EDIT, 404],
  ['DELETE', '/objects/none', EDIT, 404],
  ['PUT', '/objects/none/attrs', EDIT, 404],
  ['GET', '/layouts', ROLES, 200],
  ['GET', '/layouts/:layout', ROLES, 200],
  ['POST', '/layouts', EDIT, 400],
  ['PATCH', '/layouts/none', EDIT, 404],
  ['DELETE', '/layouts/none', EDIT, 404],
  ['PUT', '/layouts/none/objects', DESIGN, 404],
  ['POST', '/layouts/none/cameras', EDIT, 404],
  ['PATCH', '/layouts/none/cameras/none', EDIT, 404],
  ['DELETE', '/layouts/none/cameras/none', EDIT, 404],
  ['POST', '/layouts/none/widgets', EDIT, 400],
  ['GET', '/layouts/:layout/scene-editor', ROLES, 200],
  ['GET', '/layouts/:layout/scene-editor/required-parts', ROLES, 200],
  ['PUT', '/layouts/:layout/scene-editor', EDIT, 400],
  ['POST', '/layouts/:layout/scene-editor/suggest-parts', EDIT, 200],
  ['POST', '/layouts/:layout/scene-editor/analyze', EDIT, 400],
  ['GET', '/transitions', ROLES, 200],
  ['GET', '/transitions/none', ROLES, 404],
  ['POST', '/transitions', EDIT, 400],
  ['PATCH', '/transitions/none', EDIT, 400],
  ['DELETE', '/transitions/none', EDIT, 404],
  ['GET', '/specs', ROLES, 200],
  ['GET', '/specs/:spec', ROLES, 200],
  ['POST', '/specs', EDIT, 400],
  ['PATCH', '/specs/none', EDIT, 400],
  ['DELETE', '/specs/none', EDIT, 200],
  ['PUT', '/specs/none/targets', EDIT, 400],
  ['PUT', '/specs/none/acceptance', EDIT, 400],
  ['GET', '/constraints', ROLES, 200],
  ['POST', '/constraints', DESIGN, 400],
  ['PUT', '/constraints/none', DESIGN, 400],
  ['DELETE', '/constraints/none', DESIGN, 400],
  ['GET', '/ux-goal', ROLES, 200],
  ['PUT', '/ux-goal', DESIGN, 400],
  ['GET', '/spec-fragments', ROLES, 200],
  ['GET', '/spec-fragments/cleanup-todo', ROLES, 200],
  ['GET', '/spec-fragments/counts', ROLES, 200],
  ['POST', '/spec-fragments', WRITE, 400],
  ['PATCH', '/spec-fragments/none/implementation', WRITE, 400],
  ['GET', '/spec-sprints', ROLES, 200],
  ['GET', '/spec-sprints/unassigned', ROLES, 200],
  ['POST', '/spec-sprints', WRITE, 400],
  ['POST', '/spec-sprints/none/fragments', WRITE, 400],
  ['DELETE', '/spec-sprints/none/fragments/none', WRITE, 404],
  ['GET', '/data-design', ROLES, 200],
  ['PUT', '/data-design', BUILD, 400],
  ['GET', '/visuals', ROLES, 200],
  ['GET', '/visuals/none', ROLES, 404],
  ['POST', '/visuals', DESIGN, 400],
  ['PUT', '/visuals/none', DESIGN, 400],
  ['DELETE', '/visuals/none', DESIGN, 400],
  ['GET', '/ux-design/scenarios', ROLES, 200],
  ['POST', '/ux-design/scenarios', DESIGN, 400],
  ['GET', '/ux-design/scenarios/:scenario/workspace', ROLES, 200],
  ['PATCH', '/ux-design/scenarios/:scenario', DESIGN, 400],
  ['POST', '/ux-design/scenarios/:scenario/use-cases', DESIGN, 400],
  ['PATCH', '/ux-design/scenarios/:scenario/use-cases/none', DESIGN, 400],
  ['PUT', '/ux-design/scenarios/:scenario/canvas', DESIGN, 400],
  ['POST', '/ux-design/scenarios/:scenario/analysis', REVIEW, 400],
  ['POST', '/ux-design/scenarios/:scenario/proposals/none/decisions', REVIEW, 400],
  ['POST', '/ux-design/scenarios/:scenario/evidence', REVIEW, 400],
  ['POST', '/ux-design/scenarios/:scenario/canvas/image-analysis', DESIGN, 400],
  ['POST', '/ux-design/scenarios/:scenario/canvas/image-analysis/none/apply', DESIGN, 400],
  ['GET', '/ux-design/definition-todos', ROLES, 200],
  ['GET', '/domain-definitions', ROLES, 200],
  ['POST', '/domain-definitions/none/business-domains', EDIT, 400],
  ['POST', '/domain-definitions/none/business-domains/none', EDIT, 409],
  ['PUT', '/domain-definitions/none/requirements/none', EDIT, 400],
  ['GET', '/manuals', ROLES, 200],
  ['GET', '/manuals/sources', WRITE, 200],
  ['GET', '/manuals/none', ROLES, 404],
  ['PUT', '/manuals/none', WRITE, 400],
  ['POST', '/manuals/generate', WRITE, 400],
  ['GET', '/acceptance/summary', ROLES, 200],
  ['GET', '/acceptance/runs', ROLES, 200],
  ['GET', '/acceptance/runs/none', ROLES, 404],
  ['POST', '/acceptance/runs', BUILD, 400],
  ['POST', '/acceptance/runs/none/results', BUILD, 400],
  ['GET', '/spec-versions', ROLES, 200],
  ['GET', '/spec-versions/reconstructions', EDIT, 200],
  ['POST', '/spec-versions/reconstructions', EDIT, 400],
  ['POST', '/spec-versions/reconstructions/external', EDIT, 400],
  ['POST', '/spec-versions/reconstructions/none/confirm', EDIT, 404],
  ['POST', '/spec-versions/reconstructions/none/decide', EDIT, 400],
  ['POST', '/spec-versions/releases', EDIT, 400],
  ['GET', '/scene-map', ROLES, 200],
  ['GET', '/scene-map/scenes/none/capture', ROLES, 404],
  ['PUT', '/scene-map/positions', EDIT, 400],
  ['GET', '/export/flow.mmd', ROLES, 200],
  ['GET', '/export/spec.md', ROLES, 200],
  ['GET', '/export/model.json', ROLES, 200],
  ['GET', '/review-overlay', ROLES, 200],
  ['GET', '/review-overlay/manifest', ROLES, 200],
  ['GET', '/revision-tasks', ROLES, 200],
  ['GET', '/revision-tasks/none', ROLES, 404],
  ['POST', '/revision-tasks', WRITE, 400],
  ['PATCH', '/revision-tasks/none', WRITE, 400],
  ['GET', '/revision-tasks/none/images/none', ROLES, 404],
  ['DELETE', '/revision-tasks/none/images/none', WRITE, 404],
  ['POST', '/revision-tasks/none/annotations/none/apply-to-scene', EDIT, 400],
  ['DELETE', '', OWNER, 200],
];

// 表の漏れ: 転送の表 (この担当までの分) の経路は、どれも 1 行以上で当たっていなければならない
const OUTSIDE_PROJECT = ['GET /api/auth/me', 'GET /api/projects', 'POST /api/projects'];
function assertEveryRouteIsCovered() {
  const sent = [...OUTSIDE_PROJECT, ...MATRIX.map(([method, path]) => `${method} /api/projects/p1${path}`)].map((line) => line.split(' '));
  const missing = NATIVE_AREAS.filter((area) => ['core', '01-auth-projects'].includes(area.area)).flatMap((area) => area.routes)
    .filter((route) => !sent.some(([method, path]) => method === route.method && route.path.test(path)));
  assert.deepEqual(missing.map((route) => `${route.method} ${route.path.source}`), [], 'routes without a row in MATRIX');
}

// 版の記録の id は DB のトリガーが md5(random()) で、オーバーレイの版は id と時刻を含む本文の sha256 で作るので、構成ごとに変わる
function hideRandomHashes(kit) {
  const normalize = kit.normalize;
  kit.normalize = (text) => normalize(text).replace(/"id":"[0-9a-f]{32}"/g, '"id":"<md5>"').replace(/"revision":"[0-9a-f]{64}"/g, '"revision":"<sha256>"');
}

async function people(kit) {
  hideRandomHashes(kit);
  const bearer = async (...args) => ({ authorization: `Bearer ${await kit.cernere.token(...args)}` });
  const out = {};
  // reviewer の token には表示名を入れない (audit と members の display_name が null になる)
  for (const role of ROLES) out[role] = await bearer(`user-${role}`, role === 'reviewer' ? {} : { displayName: `表示 ${role}` });
  // token の role は Cernere での役割で、project の役割ではない
  out.outsider = await bearer('user-outsider', { displayName: '外の人', role: 'owner' });
  kit.seedHeaders = out.owner;
  return out;
}

async function team(kit, name) {
  const project = (await kit.seed('POST', '/api/projects', { name, org_id: 'org' })).project;
  const P = `/api/projects/${project.id}`;
  for (const role of ROLES.slice(1)) await kit.seed('POST', `${P}/members`, { user_id: `user-${role}`, role });
  return { id: project.id, P };
}

// 伏せる sha256 が正しいことは、同じ DB を読む Node 版の応答と 1 バイトも違わないことで確かめる
async function assertSameManifest(kit, path, headers) {
  const [node, target] = await Promise.all([kit.nodePort, kit.targetPort].map((port) => sendTo(port, 'GET', path, headers)));
  assert.equal(node.status, 200);
  assert.match(node.body, /"revision":"[0-9a-f]{64}"/);
  assert.equal(target.body, node.body);
}

async function matrix(kit) {
  assertEveryRouteIsCovered();
  const auth = await people(kit);
  const { P } = await team(kit, 'Roles');
  const ids = {};
  ids.domain = (await kit.seed('POST', `${P}/domains`, { name: 'Core' })).domain.id;
  ids.layout = (await kit.seed('POST', `${P}/layouts`, { name: 'Main' })).layout.id;
  ids.spec = (await kit.seed('POST', `${P}/specs`, { code: 'S-1', title: 'HP', targets: [{ kind: 'domain', ref_id: ids.domain }] })).spec.id;
  ids.scenario = (await kit.seed('POST', `${P}/ux-design/scenarios`, { name: 'S', actor: 'a', experience: 'e', goal: 'g', successOutcome: 's' })).scenario.id;
  for (const [method, path, allowed, status] of MATRIX) {
    const target = P + path.replace(/:(\w+)/g, (_, name) => ids[name]);
    const send = (who, expected, headers) => kit.request(`${method} ${path || '/'} as ${who}`, {
      method, path: target, status: expected, headers, ...(['GET', 'DELETE'].includes(method) ? {} : { body: {} }) });
    await send('nobody', 401, {});
    await send('outsider', 403, auth.outsider);
    if (path === '/review-overlay/manifest') await assertSameManifest(kit, target, auth.owner);
    // 最後の 1 行 (削除) も含め、弱い役割から順に送る
    for (const role of [...ROLES].reverse()) await send(role, allowed.includes(role) ? status : 403, auth[role]);
  }
  await kit.dump('audit', 'SELECT * FROM audit_log ORDER BY id');
}

const PNG = `data:image/png;base64,${Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 1]).toString('base64')}`;
const uuid = (n) => `00000000-0000-4000-8000-${String(n).padStart(12, '0')}`;

function imageForm(fields) {
  const parts = Object.entries(fields).map(([name, value]) => Buffer.from(`--pf-roles\r\nContent-Disposition: form-data; name="${name}"\r\n\r\n${value}\r\n`));
  return Buffer.concat([...parts, Buffer.from('--pf-roles\r\nContent-Disposition: form-data; name="image"; filename="a.png"\r\nContent-Type: image/png\r\n\r\n'),
    Buffer.from(PNG.split(',')[1], 'base64'), Buffer.from('\r\n--pf-roles--\r\n')]);
}

// Anatomia と claude の代役
async function actorsSetup({ work }) {
  const anatomia = await fakeUpstream((req, res) => (req.url === '/api/projects/Fixture/domain-organization'
    ? replyJson(res, 200, { knowledgeHead: 'fixture', domains: [{ id: 'known', name: 'Known', implementationStatus: 'implemented' }] })
    : replyJson(res, 404, { error: 'not_found' })));
  const claude = fakeCli(work, 'fake-claude', (args, text) => {
    if (args.includes('--json-schema')) return JSON.stringify({ structured_output: { candidates: [{ id: 'a', label: 'box', confidence: 1, elements: [], notes: [],
      frame: { id: 'f', name: 'frame', description: '', states: [], x: 0, y: 0, width: 10, height: 10, viewport: { width: 10, height: 10 } } }] } });
    const line = text.split('\n').find((l) => l.startsWith('ユースケース: '));
    return JSON.stringify({ candidates: [{ name: 'Core', purpose: 'p', classification: 'core', use_case_ids: [JSON.parse(line.slice(8))[0].id],
      confidence: 0.75, rationale: 'r', existing_domain_refs: ['known'] }] });
  });
  return { env: { PRAEFORMA_ANATOMIA_URL: anatomia.url, PRAEFORMA_CLAUDE_BIN: claude.bin }, replace: new Map([[anatomia.url, '<anatomia>']]), cleanup: () => anatomia.close() };
}

async function actors(kit) {
  const auth = await people(kit);
  const { P } = await team(kit, 'Actors');
  const as = (who) => async (label, method, path, status, body) => {
    // 一覧と表の並びが作成時刻の順なので、時刻をずらす
    await new Promise((ok) => setTimeout(ok, 5));
    const res = await kit.request(`${label} (${who})`, { method, path: P + path, status, headers: auth[who], ...(body === undefined ? {} : { body }) });
    return JSON.parse(res.body);
  };
  const [owner, planner, designer, programmer, reviewer] = ROLES.slice(0, 5).map(as);

  const domain = (await planner('domain', 'POST', '/domains', 201, { name: 'Core' })).domain;
  const layout = (await planner('layout', 'POST', '/layouts', 201, { name: 'Main' })).layout;
  const object = (await planner('object', 'POST', '/objects', 201, { domain_id: domain.id, label: 'Hero' })).object;
  await designer('place', 'PUT', `/layouts/${layout.id}/objects`, 403, { items: [{ object_id: object.id }] });
  const placed = (await planner('place', 'PUT', `/layouts/${layout.id}/objects`, 200, { items: [{ object_id: object.id }] })).layout_objects;
  await designer('move', 'PUT', `/layouts/${layout.id}/objects`, 200, { items: [{ id: placed[0].id, object_id: object.id, position: [1, 2, 3] }] });
  const spec = (await planner('spec', 'POST', '/specs', 201, { code: 'S-1', title: 'HP', targets: [{ kind: 'domain', ref_id: domain.id }], acceptance: [{ text: '見える' }] })).spec;
  await owner('spec update', 'PATCH', `/specs/${spec.id}`, 200, { prev_version: 1, title: 'HP 2' });
  await planner('widget', 'POST', `/layouts/${layout.id}/widgets`, 201, { widget: 'button', label: 'OK' });
  await planner('scene positions', 'PUT', '/scene-map/positions', 200, { positions: [{ layoutId: layout.id, x: 1.5, y: -2 }] });

  await designer('constraint', 'POST', '/constraints', 201, { kind: 'other', title: '予算' });
  await designer('ux goal', 'PUT', '/ux-goal', 200, { experience: 'e', design: 'd', goal: 'g', expectedRevision: 0 });
  await designer('visual', 'POST', '/visuals', 201, { kind: 'key_visual', label: 'Key', dataUrl: PNG });
  await programmer('data design', 'PUT', '/data-design', 200, { definition: { schemaVersion: 1, datasets: [] }, expectedRevision: 0 });
  await reviewer('data design', 'PUT', '/data-design', 403, { definition: { schemaVersion: 1, datasets: [] }, expectedRevision: 1 });

  // 断片とスプリント。同じ出来事の再送は、作った本人でなければ 409
  const first = { content: '断片 1', sourceEventId: uuid(1) };
  const fragment = (await reviewer('fragment', 'POST', '/spec-fragments', 201, first)).fragment;
  await reviewer('fragment again', 'POST', '/spec-fragments', 200, first);
  await programmer('fragment again', 'POST', '/spec-fragments', 409, first);
  const second = (await programmer('fragment', 'POST', '/spec-fragments', 201, { content: '断片 2', sourceEventId: uuid(2) })).fragment;
  await programmer('implementation', 'PATCH', `/spec-fragments/${fragment.id}/implementation`, 200, { expectedRevision: 1, implementationState: 'implemented', implementationEvidence: 'PR' });
  const sprint = (await designer('sprint', 'POST', '/spec-sprints', 201, { title: 'S1', fragmentIds: [fragment.id] })).sprint;
  await programmer('sprint add', 'POST', `/spec-sprints/${sprint.id}/fragments`, 200, { fragmentIds: [second.id] });
  await reviewer('sprint remove', 'DELETE', `/spec-sprints/${sprint.id}/fragments/${second.id}`, 200);

  // UX 設計。解析と提案は外を呼ばずに SQL で入れる
  const scenario = (await designer('scenario', 'POST', '/ux-design/scenarios', 201, { name: 'S', actor: 'a', experience: 'e', goal: 'g', successOutcome: 's' })).scenario;
  const S = `/ux-design/scenarios/${scenario.id}`;
  const useCase = (await designer('use case', 'POST', `${S}/use-cases`, 201, { title: 'U', userIntent: 'u', trigger: 't', successOutcome: 's' })).use_case;
  await designer('scenario reviewed', 'PATCH', S, 403, { status: 'reviewed', expectedRevision: 1 });
  await reviewer('scenario reviewed', 'PATCH', S, 403, { status: 'reviewed', expectedRevision: 1 });
  await kit.db.query(`INSERT INTO ux_analysis_runs (id, scenario_id, scenario_revision, use_case_ids, use_case_revisions, status, requested_by)
    VALUES ('an-1', $1, 1, $2::jsonb, $3::jsonb, 'completed', 'someone')`, [scenario.id, JSON.stringify([useCase.id]), JSON.stringify({ [useCase.id]: 1 })]);
  await kit.db.query(`INSERT INTO ux_boundary_proposals (id, analysis_id, scenario_id, use_case_ids, name, purpose, classification, confidence, rationale)
    VALUES ('pr-1', 'an-1', $1, $2::jsonb, 'Core one', 'p', 'core', 80, 'why')`, [scenario.id, JSON.stringify([useCase.id])]);
  await kit.db.query(`INSERT INTO ux_image_analyses (id, scenario_id, base_canvas_revision, image_fingerprint, status, candidates, requested_by)
    VALUES ('img-1', $1, 1, 'fp', 'completed', $2::jsonb, 'someone')`, [scenario.id, JSON.stringify([{ id: 'c1', elements: [],
    frame: { id: 'orig', name: 'From image', description: '', states: [], x: 0, y: 0, width: 10, height: 10, viewport: { width: 1, height: 1 } } }])]);
  await reviewer('decision', 'POST', `${S}/proposals/pr-1/decisions`, 201, { action: 'reject', expected_proposal_revision: 1, rationale: 'r' });
  await reviewer('evidence', 'POST', `${S}/evidence`, 201, { targetKind: 'use_case', targetId: useCase.id, kind: 'test', sourceProjectKey: 'k', sourceRevision: 'r',
    sourceRef: 'a', status: 'pass', expectedScenarioRevision: 1, expectedUseCaseRevision: 1 });
  await planner('image apply', 'POST', `${S}/canvas/image-analysis/img-1/apply`, 200, { expected_canvas_revision: 1, candidate_ids: ['c1'] });
  await designer('canvas', 'PUT', `${S}/canvas`, 200, { expected_revision: 2, frames: [], elements: [], transitions: [] });
  // 解析を頼んだ人 (requested_by)。Anatomia と CLI は代役
  await owner('link Anatomia', 'PATCH', '', 200, { anatomia_repo: 'Fixture' });
  await reviewer('boundary analysis', 'POST', `${S}/analysis`, 201, { expected_revision: 1 });
  await kit.request('image analysis (designer)', { method: 'POST', path: `${P}${S}/canvas/image-analysis`, status: 201,
    raw: imageForm({ expected_canvas_revision: '3' }), headers: { ...auth.designer, 'content-type': 'multipart/form-data; boundary=pf-roles' } });

  const run = (await programmer('acceptance run', 'POST', '/acceptance/runs', 201, { layout_id: layout.id, platform: 'web' })).run;
  await designer('acceptance results', 'POST', `/acceptance/runs/${run.id}/results`, 200, { results: [] });

  // 仕様の版: 外で作った案の登録、確定、リリース
  const change = { specId: null, domainId: domain.id, title: '断片から', description: '本文', fragmentIds: [fragment.id], rationale: '理由' };
  const { proposal } = await planner('proposal', 'POST', '/spec-versions/reconstructions/external', 201, { fragmentIds: [fragment.id], plan: { changes: [change], deferred: [] } });
  await planner('confirm', 'POST', `/spec-versions/reconstructions/${proposal.id}/confirm`, 200, {});
  const { head } = await owner('versions', 'GET', '/spec-versions', 200);
  await owner('release', 'POST', '/spec-versions/releases', 200, { expectedRevision: head.revision, note: '最初の版' });

  // ライブレビューの仕様修正タスク
  const submission = { schema: 'pf-live-review/1', clientSubmissionId: '0b6f2a1e-4c3d-4e5f-8a9b-0c1d2e3f4a5b', createdAt: '2026-12-22T05:00:00.000Z',
    app: { name: 'SDK', build: '1.0.0', platform: 'web', engine: 'web' },
    shots: [{ id: 's1', scene: { layoutId: layout.id, name: 'Main' }, viewport: { width: 200, height: 400, scale: 2 }, frame: 7, paused: true,
      image: { contentType: 'image/png', dataBase64: PNG.split(',')[1] } }],
    annotations: [{ id: 'a1', shotId: 's1', kind: 'select', note: 'HP を左上へ', rect: [120, 80, 2400, 300], target: { kind: 'dom', id: 'hp', label: 'HP', attrs: {} } }] };
  const task = (await reviewer('revision task', 'POST', '/revision-tasks', 201, submission)).task;
  await designer('revision task again', 'POST', '/revision-tasks', 409, submission);
  await designer('revision task status', 'PATCH', `/revision-tasks/${task.id}`, 200, { expectedRevision: 1, status: 'in_progress' });
  await programmer('revision image delete', 'DELETE', `/revision-tasks/${task.id}/images/s1`, 200);

  // 表に残った利用者
  const digest = createHash('sha256').update(JSON.stringify(submission)).digest('hex');
  assert.equal((await kit.db.query('SELECT payload_sha256 FROM spec_revision_tasks')).rows[0].payload_sha256, digest);
  const { rows: columns } = await kit.db.query(`SELECT table_name, column_name FROM information_schema.columns
    WHERE table_schema = 'public' AND (column_name LIKE '%\\_by' OR column_name IN ('user_id', 'owner_user_id', 'actor_user_id'))
    ORDER BY table_name, column_name`);
  for (const { table_name: table, column_name: column } of columns) {
    await kit.dump(`${table}.${column}`, `SELECT "${column}" AS who, count(*)::int AS rows FROM "${table}" GROUP BY 1 ORDER BY 1 NULLS FIRST`);
  }
  await kit.dump('version actors', `SELECT kind, payload->>'actor' AS who, count(*)::int AS rows FROM spec_version_logs GROUP BY 1, 2 ORDER BY 1, 2 NULLS FIRST`);
  await kit.dump('audit', 'SELECT * FROM audit_log ORDER BY id');
}

export default [
  { name: '01-roles-matrix', multiUser: true, run: matrix },
  { name: '01-roles-actors', multiUser: true, setup: actorsSetup, run: actors },
];
