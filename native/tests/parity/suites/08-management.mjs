// 担当08: Cc 連携 (/cc)、管理イベントの送信、最近の出来事 (/events)。Concordia はすべてこのプロセスの中の代役。
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { fakeUpstream, replyJson } from '../kit.mjs';
import { freePort, send } from '../lib.mjs';

const PNG = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 1]).toString('base64');

/** 画面 2 枚・遷移 2 本・要件 3 件・ドメイン 2 つ (片方だけ Anatomia と連携)。 */
async function screenFlow(kit, name = 'Cc') {
  const project = (await kit.seed('POST', '/api/projects', { name, org_id: 'org' })).project;
  const P = `/api/projects/${project.id}`;
  const linked = (await kit.seed('POST', `${P}/domains`, { name: 'Title', anatomia_domain: 'title-screen' })).domain;
  const plain = (await kit.seed('POST', `${P}/domains`, { name: 'Unlinked' })).domain;
  const title = (await kit.seed('POST', `${P}/layouts`, { name: 'タイトル', description: '最初の画面' })).layout;
  const home = (await kit.seed('POST', `${P}/layouts`, { name: 'ホーム' })).layout;
  const object = (await kit.seed('POST', `${P}/objects`, { domain_id: linked.id, label: 'StartButton' })).object;
  await kit.seed('PUT', `${P}/objects/${object.id}/attrs`, { attrs: [{ key: 'widget', value: 'button' }, { key: 'label', value: 'はじめる' }, { key: 'action', value: 'navigate' }] });
  const placed = await kit.seed('PUT', `${P}/layouts/${title.id}/objects`, { items: [{ object_id: object.id }] });
  const placement = placed.layout_objects[0].id;
  const tap = (await kit.seed('POST', `${P}/transitions`, { from_layout_id: title.id, to_layout_id: home.id, source_object_id: placement, trigger: 'tap', condition: 'セーブあり' })).transition;
  const back = (await kit.seed('POST', `${P}/transitions`, { from_layout_id: home.id, to_layout_id: title.id, trigger: 'event:back', label: '戻る' })).transition;
  const spec = (code, targets, extra = {}) => kit.seed('POST', `${P}/specs`, { code, title: `要件 ${code}`, targets, ...extra });
  await spec('S-1', [{ kind: 'domain', ref_id: linked.id }, { kind: 'layout', ref_id: title.id }],
    { description: '1 行目\n2 行目', acceptance: [{ text: '押せる' }, { text: '遷移する' }] });
  await spec('S-2', [{ kind: 'domain', ref_id: linked.id }]);
  await spec('S-3', [{ kind: 'domain', ref_id: plain.id }]);
  return { project, P, title, home, tap, back, linked };
}

async function ccFlow(kit) {
  const { cc, state } = kit.setup;
  const { project, P, title, home, tap, back, linked } = await screenFlow(kit);
  await kit.db.query("UPDATE projects SET anatomia_repo = 'LUDIARS/Game' WHERE id = $1", [project.id]);
  const other = (await kit.seed('POST', '/api/projects', { name: 'Other', org_id: 'org' })).project;
  const O = `/api/projects/${other.id}`;
  const status = (label, path = P, code = 200) => kit.request(label, { method: 'GET', path: `${path}/cc/status`, status: code });
  const ccSend = (label, body, status, { path = P, raw } = {}) => kit.request(`send ${label}`, { method: 'POST', path: `${path}/cc/send`, status, body, raw });
  const sync = (label, code = 200, path = P) => kit.request(`sync ${label}`, { method: 'POST', path: `${path}/cc/sync`, status: code });
  const pause = () => new Promise((ok) => setTimeout(ok, 5)); // 作成時刻で並ぶので ms をずらす

  await status('status empty');
  await sync('empty');
  // 本文の検査と、断る対象
  await ccSend('not json', undefined, 400, { raw: '{' });
  await ccSend('empty', {}, 400);
  await ccSend('bad kind', { target_kind: 'domain', target_id: '', note: 5, call_name: 'x' }, 400);
  await ccSend('long note', { target_kind: 'spec', target_id: 'S-1', note: 'x'.repeat(4001) }, 400);
  await ccSend('missing spec', { target_kind: 'spec', target_id: 'S-404' }, 404);
  await ccSend('missing layout', { target_kind: 'layout', target_id: tap.id }, 404);
  await ccSend('missing transition', { target_kind: 'transition', target_id: title.id }, 404);
  await ccSend('unlinked screen', { target_kind: 'layout', target_id: home.id }, 400);
  await ccSend('unlinked source', { target_kind: 'transition', target_id: back.id }, 400);
  await ccSend('unlinked domain', { target_kind: 'spec', target_id: 'S-3' }, 400);
  await ccSend('other project target', { target_kind: 'layout', target_id: title.id }, 404, { path: O });
  await ccSend('not a member', { target_kind: 'spec', target_id: 'S-1' }, 403, { path: '/api/projects/missing' });
  await status('status not a member', '/api/projects/missing', 403);
  await sync('not a member', 403, '/api/projects/missing');
  assert.equal(cc.requests.length, 0);

  // 送出。知らないキー (template・cwd) は捨てる
  await ccSend('spec on a screen', { target_kind: 'spec', target_id: 'S-1', note: '急ぎ\n2 行目', call_name: 'evil', cwd: '/' }, 201);
  await pause();
  await ccSend('spec on a domain', { target_kind: 'spec', target_id: 'S-2', note: '' }, 201);
  await pause();
  await ccSend('layout', { target_kind: 'layout', target_id: title.id }, 201);
  await pause();
  await ccSend('transition', { target_kind: 'transition', target_id: tap.id }, 201);
  // 前の版の Concordia の形も読む。同じ run は一意制約で 409
  state.invoke = (res) => replyJson(res, 200, { run_id: 'run-1' });
  await ccSend('duplicate run', { target_kind: 'spec', target_id: 'S-1' }, 409);
  // 相手の失敗
  const failures = [
    ['error json', 502, (res) => replyJson(res, 409, { error: 'busy', n: 1.50, deep: [null, true] })],
    ['error text', 502, (res) => { res.writeHead(500); res.end('oops'); }],
    ['no run id', 502, (res) => replyJson(res, 200, { run_id: 5 })],
    ['no id in the run', 502, (res) => replyJson(res, 200, { ok: true, run: { status: 'spawned' } })],
    ['run is null', 502, (res) => replyJson(res, 200, { ok: true, run: null })],
    ['not json', 502, (res) => { res.writeHead(200); res.end('<html>'); }],
    ['null', 502, (res) => replyJson(res, 200, null)],
    ['empty 204', 502, (res) => { res.writeHead(204); res.end(); }],
    ['disconnect', 502, (res) => res.socket.destroy()],
  ];
  for (const [label, code, answer] of failures) {
    state.invoke = answer;
    await ccSend(label, { target_kind: 'spec', target_id: 'S-2' }, code);
  }
  state.invoke = (res) => replyJson(res, 200, { run_id: 'run 特別/?', prompt_file_path: 7 });
  await pause();
  await ccSend('odd run id', { target_kind: 'spec', target_id: 'S-2' }, 201);
  // 長すぎる依頼は送らずに断る。数えるのは JS の length (絵文字は 2)
  const sent = cc.requests.length;
  await kit.seed('POST', `${P}/specs`, { code: 'S-9', title: '長い', description: '😀'.repeat(9_990), targets: [{ kind: 'domain', ref_id: linked.id }] });
  await ccSend('too long', { target_kind: 'spec', target_id: 'S-9' }, 400);
  assert.equal(cc.requests.length, sent);
  await status('status after');

  // 取り込み。終わった run は二度と聞かない
  await sync('queued');
  Object.assign(state.runs, { 'run-1': 'running', 'run-2': 'completed', 'run-3': 'spawn_failed', 'run-4': 'blocked' });
  await sync('each status');
  state.runs['run-1'] = null; // 404
  state.runs['run-4'] = 'launching';
  await sync('one failure');
  await status('status other project', O);
  await sync('other project', 200, O);
  await kit.dump('cc_links', 'SELECT * FROM cc_links ORDER BY created_at, id');
  await kit.dump('audit', "SELECT * FROM audit_log WHERE action LIKE 'cc.%' ORDER BY id");
  kit.record('requests', cc.requests);

  // 背景の取り込み (30 秒ごと)。転送する構成でも 1 回の周期で 1 度だけ聞く
  await kit.db.query("UPDATE cc_links SET status = 'done' WHERE cc_id <> 'run-4'");
  state.runs['run-4'] = 'completed';
  const before = cc.requests.length;
  await kit.until('background sync', async () => (await kit.db.query("SELECT 1 FROM cc_links WHERE cc_id = 'run-4' AND status = 'done'")).rowCount === 1, 45_000);
  await new Promise((ok) => setTimeout(ok, 300));
  kit.record('background requests', cc.requests.slice(before));
}

/** 今の Concordia と同じ形で、run-1 から順に返し、状態は state.runs で変えられる Concordia。 */
async function concordia() {
  const state = { invoke: null, runs: {}, count: 0 };
  const cc = await fakeUpstream((req, res) => {
    if (req.method === 'POST' && req.url === '/base/v1/delegation/invoke') {
      if (state.invoke) return state.invoke(res);
      state.count += 1;
      state.runs[`run-${state.count}`] = 'queued';
      return replyJson(res, 200, { ok: true, run: { id: `run-${state.count}`, status: 'spawned' }, rendered_prompt: 'x', prompt_file_path: state.count === 2 ? null : `/prompts/${state.count}.md` });
    }
    const run = decodeURIComponent(req.url.match(/^\/base\/v1\/delegation\/runs\/([^/?]+)$/)?.[1] ?? '');
    if (req.method !== 'GET' || !run || state.runs[run] === null) return replyJson(res, 404, { error: 'not_found' });
    return replyJson(res, 200, { run: { status: state.runs[run], id: run } });
  });
  return { cc, state };
}

const canvas = (expected_revision) => ({ expected_revision, transitions: [],
  frames: [{ id: 'f1', name: 'F', description: '', states: [], x: 0, y: 0, width: 100, height: 200, viewport: { width: 390, height: 844 } }],
  elements: [{ id: 'e1', frame_id: 'f1', kind: 'button', label: 'e1', x: 1, y: 2, width: 3, height: 4, sample_text: null,
    dynamic: { enabled: true, source: 'api', update_condition: null }, follow: null }] });
const liveReview = (layoutId) => ({
  schema: 'pf-live-review/1', clientSubmissionId: '0b6f2a1e-4c3d-4e5f-8a9b-0c1d2e3f4a5b', createdAt: '2026-12-22T05:00:00.000Z',
  app: { name: 'App', build: '1.0.0', platform: 'web', engine: 'web' },
  shots: [{ id: 's1', scene: { layoutId, frameId: 'f1', name: 'Main' }, viewport: { width: 200, height: 400, scale: 2 }, frame: 7, paused: true,
    image: { contentType: 'image/png', dataBase64: PNG } }],
  annotations: [{ id: 'a1', shotId: 's1', kind: 'layout', note: '左へ', target: { kind: 'dom', id: 'api', attrs: { pfId: 'e1' } },
    rect: [1000, 1000, 1500, 500], toRect: [500, 750, 1500, 500], host: { unit: 'px', from: [20, 40, 30, 20], to: [10, 30, 30, 20] } }],
});

/**
 * 受けたイベントを、構成によらない形にする。event_key は DB の行 (監査・断片・再構成) から計算し直して名前に置き換え、
 * observed_at はその行の時刻と同じかを見る。計算し直せないものはそのまま残るので差になる。
 */
export async function describeEvents(kit, requests, extra = []) {
  const rows = async (sql) => (await kit.db.query(sql)).rows;
  const sources = [
    ...(await rows('SELECT id, project_id, action, target_id, created_at FROM audit_log')).map((r) => ({ label: `audit ${r.action}`, change: `audit:${r.id}`, ...r })),
    ...(await rows('SELECT id AS target_id, project_id, created_at FROM spec_fragments')).map((r) => ({ label: 'fragment', change: 'fragment:created', ...r })),
    ...(await rows('SELECT id AS target_id, project_id FROM spec_reconstructions')).map((r) => ({ label: 'reconstruction', change: 'reconstruction:confirmed', ...r })),
    ...extra,
  ];
  const known = new Map(sources.flatMap((s) => ['spec', 'scene', 'domain'].map((entity) =>
    [`pf:${entity}:${createHash('sha256').update(JSON.stringify([s.project_id, s.target_id, s.change])).digest('hex')}`, s])));
  return requests.map((request) => {
    const event = JSON.parse(request.body);
    const source = known.get(event.event_key);
    if (!source) return request;
    const at = source.created_at ? event.observed_at === source.created_at.getTime() : Math.abs(event.observed_at - Date.now()) < 60_000;
    return { ...request, body: request.body.replace(event.event_key, `<${source.label}>`).replace(String(event.observed_at), at ? '<at>' : '<wrong time>') };
  });
}

async function managementEvents(kit) {
  const { cc, state } = kit.setup;
  const project = (await kit.seed('POST', '/api/projects', { name: 'Events', org_id: 'org' })).project;
  const P = `/api/projects/${project.id}`;
  let sent = 0;
  /** 1 つの書き込みと、それで増えるはずのイベントの数。 */
  const write = async (label, method, path, status, body, events = 0) => {
    const res = await kit.request(label, { method, path: `${P}${path}`, status, body });
    sent += events;
    return res.body ? JSON.parse(res.body) : null;
  };
  const settle = () => kit.until(`${sent} events`, () => cc.requests.length >= sent);

  // 500 の後に同じ内容を送り直す (5 秒後)
  state.answers.push(500);
  const core = (await write('domain create', 'POST', '/domains', 201, { name: 'Core', definition: { kind: 'core', value: '核' } }, 2)).domain;
  await kit.until('first attempt', () => cc.requests.length === 1);
  const failedAt = Date.now();
  await settle();
  kit.record('retried after about 5 seconds', Date.now() - failedAt > 4000 && Date.now() - failedAt < 9000);
  kit.record('retried with the same body', cc.requests[0].body === cc.requests[1].body);

  // 相手が断っても捨てるだけで、次は送る
  state.answers.push(403);
  const biz = (await write('domain create refused', 'POST', '/domains', 201, { name: 'Biz', definition: { kind: 'business', value: '業' } }, 1)).domain;
  await write('domain create conflict', 'POST', '/domains', 409, { name: 'Biz' });
  await write('domain update', 'PATCH', `/domains/${biz.id}`, 200, { description: 'x' }, 1);
  await write('business assign', 'POST', `/domain-definitions/${core.id}/business-domains`, 200, { businessIds: [biz.id] }, 1);
  await write('business assign one', 'POST', `/domain-definitions/${core.id}/business-domains/${biz.id}`, 200, undefined, 1);

  const spec = (await write('spec create', 'POST', '/specs', 201, { code: 'S-1', title: 'T', targets: [{ kind: 'domain', ref_id: core.id }] }, 1)).spec;
  await write('spec create conflict', 'POST', '/specs', 409, { code: 'S-1', title: 'T', targets: [{ kind: 'domain', ref_id: core.id }] });
  await write('spec update', 'PATCH', `/specs/${spec.id}`, 200, { title: 'T2', prev_version: 1 }, 1);
  await write('spec update stale', 'PATCH', `/specs/${spec.id}`, 409, { title: 'T3', prev_version: 1 });
  await write('spec targets', 'PUT', `/specs/${spec.id}/targets`, 200, { targets: [{ kind: 'domain', ref_id: core.id }] }, 1);
  await write('spec acceptance', 'PUT', `/specs/${spec.id}/acceptance`, 200, { items: [{ text: 'ok' }] }, 1);
  await write('requirement link', 'PUT', `/domain-definitions/${biz.id}/requirements/${spec.id}`, 200, { linked: true }, 1);
  await write('requirement unlink', 'PUT', `/domain-definitions/${biz.id}/requirements/${spec.id}`, 200, { linked: false }, 1);

  const layout = (await write('layout create', 'POST', '/layouts', 201, { name: 'Main' }, 1)).layout;
  await write('layout update', 'PATCH', `/layouts/${layout.id}`, 200, { name: 'Main 2' }, 1);
  await write('placements replace', 'PUT', `/layouts/${layout.id}/objects`, 200, { items: [] }, 1);
  await write('scene save', 'PUT', `/layouts/${layout.id}/scene-editor`, 200, { canvas: canvas(0), sources: [] }, 1);
  await write('scene save stale', 'PUT', `/layouts/${layout.id}/scene-editor`, 409, { canvas: canvas(0), sources: [] });
  const task = (await write('revision submit', 'POST', '/revision-tasks', 201, liveReview(layout.id), 0)).task;
  await write('scene apply', 'POST', `/revision-tasks/${task.id}/annotations/a1/apply-to-scene`, 200, { expectedRevision: 1, expectedSceneRevision: 1 }, 1);

  // 通知しない書き込み
  const object = (await write('object create', 'POST', '/objects', 201, { domain_id: core.id, label: 'O' })).object;
  await write('object delete', 'DELETE', `/objects/${object.id}`, 200);
  await write('transition create', 'POST', '/transitions', 201, { from_layout_id: layout.id, to_layout_id: layout.id });

  const fragment = async (label, n, status, events) => (await write(`fragment ${label}`, 'POST', '/spec-fragments', status,
    { content: `断片 ${n}`, sourceEventId: `00000000-0000-4000-8000-00000000000${n}` }, events)).fragment;
  const [f1, f2] = [await fragment('create', 1, 201, 1), await fragment('create second', 2, 201, 1)];
  await fragment('replay', 1, 200, 0);
  const propose = async (label, id) => (await write(`propose ${label}`, 'POST', '/spec-versions/reconstructions/external', 201, { fragmentIds: [id],
    plan: { changes: [{ specId: null, domainId: core.id, title: label, description: 'd', fragmentIds: [id], rationale: 'r' }], deferred: [] } })).proposal;
  const first = await propose('confirm', f1.id);
  await write('confirm', 'POST', `/spec-versions/reconstructions/${first.id}/confirm`, 200, undefined, 1);
  await write('confirm again', 'POST', `/spec-versions/reconstructions/${first.id}/confirm`, 409);
  const second = await propose('decide', f2.id);
  await write('decide', 'POST', `/spec-versions/reconstructions/${second.id}/decide`, 200, { rejectedChanges: [{ index: 0, reason: '不要' }] }, 1);

  await write('spec delete', 'DELETE', `/specs/${spec.id}`, 200, undefined, 1);
  // Node 版の削除は、無い id でも監査に残してイベントを送る (そのまま写している)
  await write('spec delete missing', 'DELETE', '/specs/missing%20spec', 200, undefined, 1);
  await write('layout delete', 'DELETE', `/layouts/${layout.id}`, 200, undefined, 1);
  await write('domain delete', 'DELETE', `/domains/${biz.id}`, 200, undefined, 1);
  await settle();
  // 二重に送っていないこと (転送する構成では Node と C++ の両方が送信を有効にしている)
  await new Promise((ok) => setTimeout(ok, 500));
  kit.record('event count', { expected: sent, received: cc.requests.length });
  for (const event of await describeEvents(kit, cc.requests)) kit.record('event', event);
  await kit.dump('audit', 'SELECT * FROM audit_log ORDER BY id');
}

/** 出来事の表を決まった時刻で直接作る。 */
async function seedEvents(kit, pid) {
  const at = (s) => `2026-11-19 03:00:${String(s).padStart(2, '0')}.123456+00`;
  const fragment = (id, content, source, by, time) => kit.db.query(
    'INSERT INTO spec_fragments (id, project_id, content, source, source_event_id, created_by, created_at) VALUES ($1, $2, $3, $4, $1, $5, $6)', [id, pid, content, source, by, time]);
  const audit = (action, kind, target, name, time) => kit.db.query(
    'INSERT INTO audit_log (project_id, actor_user_id, actor_display_name, action, target_kind, target_id, created_at) VALUES ($1, $2, $3, $4, $5, $6, $7)', [pid, 'user-x', name, action, kind, target, time]);
  await kit.db.query('DELETE FROM audit_log WHERE project_id = $1', [pid]);
  await fragment('frag-a', '  ボタンを\n\n大きく\u3000する ', 'cc-skill', 'u1', at(1));
  await fragment('frag-b', `${'a'.repeat(79)}😀 続き`, 'pf', 'u1', at(1)); // 80 文字目で絵文字が割れる
  await fragment('frag-c', 'あ'.repeat(81), 'pf', 'u1', '2026-11-19 12:00:01.123999+09'); // 時差の違う同じ ms
  await fragment('frag-d', 'x', ' ', 'u1', '2026-11-19 03:00:01.124+00');
  await kit.db.query("DELETE FROM spec_version_logs WHERE project_id = $1", [pid]);
  const version = (id, revision, kind, time) => kit.db.query(
    "INSERT INTO spec_version_logs (id, project_id, version, revision, kind, payload, created_at) VALUES ($1, $2, $3, $4, $5, '{}', $6)", [id, pid, `1.0.${revision}`, revision, kind, time]);
  await version('ver-1', 901, 'reconstruction', '2026-11-19T03:00:01.123Z');
  await version('ver-2', 902, 'release', String(Date.parse('2026-11-19T03:00:03Z')));
  await version('ver-3', 903, 'fragment-added', '');
  await audit('scene.save', 'layout', 'L1', '山田', at(1));
  await audit('spec.update', 'spec', 'S1', null, at(1));
  await audit('object.delete', 'object', null, ' ', at(5));
  await audit('transition.create', 'transition', 'T1', 'x', at(6));
  await audit('project.update', 'project', pid, 'x', at(7));
  await audit('layout.create', 'camera', 'C1', 'x', at(8));
}

async function projectEvents(kit) {
  const project = (await kit.seed('POST', '/api/projects', { name: 'Dashboard', org_id: 'org' })).project;
  const P = `/api/projects/${project.id}`;
  const list = (label, query = '', status = 200, path = P) => kit.request(`events ${label}`, { method: 'GET', path: `${path}/events${query}`, status,
    // 応答の時刻は記録で <ts> になるので、決まった時刻は ms の数でも残して比べる
    check: (res) => status === 200 && kit.record(`events ${label} times`, JSON.parse(res.body).items.map((item) => Date.parse(item.at))) });
  await list('empty');
  await seedEvents(kit, project.id);
  await list('merged');
  for (const query of ['?limit=1', '?limit=3', '?limit=5&limit=1', '?limit=0x2', '?limit=%202%20', '?limit=1e1', '?limit=500']) await list(query, query);
  for (const query of ['?limit=', '?limit=0', '?limit=-1', '?limit=1.5', '?limit=x', '?limit=1e400']) await list(query, query, 400);
  await list('not a member', '?limit=x', 403, '/api/projects/missing');
  // 上限 100。同じ時刻は id の大きい順なので、audit_log の id の付き方に左右されないよう 1 ms ずつずらす
  for (let i = 0; i < 130; i += 1) {
    await kit.db.query("INSERT INTO spec_fragments (id, project_id, content, source, source_event_id, created_by, created_at) VALUES ($1, $2, $3, 'pf', $1, 'u', $4)",
      [`many-${i}`, project.id, `本文 ${i}`, new Date(Date.parse('2026-11-20T00:00:00Z') + i)]);
  }
  // 断片の登録でトリガーが作る版の記録は、id が乱数で構成ごとに違うので除く
  await kit.db.query("DELETE FROM spec_version_logs WHERE project_id = $1 AND id NOT LIKE 'ver-%'", [project.id]);
  await list('default limit');
  await list('capped', '?limit=101');
  // 実際の書き込みが並ぶこと
  const other = (await kit.seed('POST', '/api/projects', { name: 'Live', org_id: 'org' })).project;
  const O = `/api/projects/${other.id}`;
  const write = async (label, method, path, status, body) => {
    await new Promise((ok) => setTimeout(ok, 5));
    return JSON.parse((await kit.request(label, { method, path: `${O}${path}`, status, body })).body);
  };
  const domain = (await write('domain', 'POST', '/domains', 201, { name: 'D' })).domain;
  const layout = (await write('layout', 'POST', '/layouts', 201, { name: 'L' })).layout;
  await write('spec', 'POST', '/specs', 201, { code: 'S', title: 'T', targets: [{ kind: 'domain', ref_id: domain.id }] });
  await write('fragment', 'POST', '/spec-fragments', 201, { content: '断片', sourceEventId: '00000000-0000-4000-8000-000000000001' });
  await write('layout delete', 'DELETE', `/layouts/${layout.id}`, 200);
  // 版の記録はトリガーが作り、id と断片の行と前後しうる時刻は構成ごとに変わるので、除いて比べる
  const { items } = JSON.parse((await send(kit.targetPort, 'GET', `${O}/events`, kit.defaultHeaders)).body);
  kit.record('events live', items.filter((item) => item.kind !== 'systematize').map(({ id, ...item }) => ({ id: id.replace(/^(audit:)\d+$/, '$1<n>'), ...item })));
}

export default [
  {
    name: '08-cc',
    async setup() {
      const { cc, state } = await concordia();
      return {
        cc, state, cleanup: () => cc.close(), replace: [[cc.url, '<cc>']],
        // 管理イベントは別の suite で見る。CONCORDIA_URL は両方に効くので使わない
        env: { PRAEFORMA_CC_URL: `${cc.url}/base//`, PRAEFORMA_CC_TOKEN: 'fake-token', PRAEFORMA_CC_TEMPLATE: 'praeforma-implement', CONCORDIA_MANAGEMENT_EVENTS_URL: 'off' },
        helperEnv: { PRAEFORMA_CC_URL: undefined },
      };
    },
    run: ccFlow,
  },
  {
    name: '08-cc-unconfigured',
    setup: () => ({ env: { PRAEFORMA_CC_URL: undefined, PRAEFORMA_CC_TOKEN: undefined, PRAEFORMA_CC_TEMPLATE: undefined } }),
    async run(kit) {
      const { P } = await screenFlow(kit);
      await kit.request('status', { method: 'GET', path: `${P}/cc/status`, status: 200 });
      // 設定が無ければ、本文を見る前に 503
      await kit.request('send', { method: 'POST', path: `${P}/cc/send`, status: 503, raw: '{' });
      await kit.request('sync', { method: 'POST', path: `${P}/cc/sync`, status: 503 });
      await kit.request('send not a member', { method: 'POST', path: '/api/projects/missing/cc/send', status: 403, body: {} });
    },
  },
  {
    name: '08-cc-unreachable',
    async setup() {
      // CONCORDIA_URL は Cc の接続先と管理イベントの両方に効く。ここでは Cc だけを見る
      const url = `http://127.0.0.1:${await freePort()}`;
      return { env: { CONCORDIA_URL: url, PRAEFORMA_CC_TEMPLATE: 'praeforma-implement', CONCORDIA_MANAGEMENT_EVENTS_URL: 'off' }, helperEnv: { CONCORDIA_URL: undefined }, replace: [[url, '<cc>']] };
    },
    async run(kit) {
      const { project, P } = await screenFlow(kit);
      await kit.request('status', { method: 'GET', path: `${P}/cc/status`, status: 200 });
      await kit.request('send', { method: 'POST', path: `${P}/cc/send`, status: 502, body: { target_kind: 'spec', target_id: 'S-1' } });
      await kit.db.query("INSERT INTO cc_links (id, project_id, target_kind, target_id, cc_kind, cc_id, created_at, updated_at) VALUES ('l1', $1, 'spec', 'S-1', 'delegation_run', 'r1', '2026-12-01', '2026-12-01'), ('l2', $1, 'spec', 'S-1', 'taskflow_task', 't1', '2026-12-02', '2026-12-02')", [project.id]);
      await kit.request('sync', { method: 'POST', path: `${P}/cc/sync`, status: 200 });
      await kit.dump('cc_links', 'SELECT * FROM cc_links ORDER BY id');
    },
  },
  {
    name: '08-cc-no-template',
    async setup() {
      const { cc, state } = await concordia();
      return { cc, state, cleanup: () => cc.close(), env: { PRAEFORMA_CC_URL: `${cc.url}/base`, PRAEFORMA_CC_TEMPLATE: '', PRAEFORMA_CC_TOKEN: '' }, helperEnv: { PRAEFORMA_CC_URL: undefined } };
    },
    async run(kit) {
      const { project, P } = await screenFlow(kit);
      await kit.request('status', { method: 'GET', path: `${P}/cc/status`, status: 200 });
      await kit.request('send', { method: 'POST', path: `${P}/cc/send`, status: 400, body: { target_kind: 'spec', target_id: 'S-1' } });
      await kit.db.query("INSERT INTO cc_links (id, project_id, target_kind, target_id, cc_kind, cc_id) VALUES ('l1', $1, 'spec', 'S-1', 'delegation_run', 'run-9')", [project.id]);
      await kit.request('sync without a token', { method: 'POST', path: `${P}/cc/sync`, status: 200 });
      kit.record('requests', kit.setup.cc.requests);
    },
  },
  {
    name: '08-management-events',
    async setup() {
      const state = { answers: [] };
      const cc = await fakeUpstream((req, res) => { res.writeHead(state.answers.shift() ?? 200); res.end(); });
      return { cc, state, cleanup: () => cc.close(), env: { CONCORDIA_MANAGEMENT_EVENTS_URL: `${cc.url}/hooks/events` }, helperEnv: { CONCORDIA_MANAGEMENT_EVENTS_URL: 'off' } };
    },
    run: managementEvents,
  },
  {
    name: '08-management-events-default-path',
    async setup() {
      const cc = await fakeUpstream((req, res) => { res.writeHead(200); res.end(); });
      return { cc, cleanup: () => cc.close(), env: { CONCORDIA_URL: `${cc.url}/ignored` }, helperEnv: { CONCORDIA_URL: 'off' } };
    },
    async run(kit) {
      const project = (await kit.seed('POST', '/api/projects', { name: 'E', org_id: 'org' })).project;
      await kit.request('domain', { method: 'POST', path: `/api/projects/${project.id}/domains`, status: 201, body: { name: 'D' } });
      await kit.until('event', () => kit.setup.cc.requests.length === 1);
      kit.record('events', await describeEvents(kit, kit.setup.cc.requests));
    },
  },
  {
    name: '08-management-events-invalid-url',
    // 送り先が不正でも起動は止めず、保存もふつうに終わる
    setup: () => ({ env: { CONCORDIA_MANAGEMENT_EVENTS_URL: 'http://cc.example.test/' } }),
    async run(kit) {
      const project = (await kit.seed('POST', '/api/projects', { name: 'E', org_id: 'org' })).project;
      await kit.request('domain', { method: 'POST', path: `/api/projects/${project.id}/domains`, status: 201, body: { name: 'D' } });
      await kit.dump('audit', 'SELECT * FROM audit_log ORDER BY id');
    },
  },
  { name: '08-project-events', run: projectEvents },
  {
    name: '08-multi-user',
    multiUser: true,
    async setup() {
      const { cc, state } = await concordia();
      return { cc, state, cleanup: () => cc.close(), env: { PRAEFORMA_CC_URL: `${cc.url}/base`, PRAEFORMA_CC_TEMPLATE: 't', CONCORDIA_MANAGEMENT_EVENTS_URL: 'off' }, helperEnv: { PRAEFORMA_CC_URL: undefined } };
    },
    async run(kit) {
      const bearer = async (sub, claims) => ({ authorization: `Bearer ${await kit.cernere.token(sub, claims)}` });
      kit.seedHeaders = await bearer('user-owner', { displayName: 'オーナー' });
      const { P } = await screenFlow(kit);
      await kit.db.query('DELETE FROM spec_version_logs'); // トリガーが作る id が乱数なので除く
      const people = { owner: [kit.seedHeaders, true], outsider: [await bearer('user-outsider'), false], 'no token': [{}, false] };
      for (const role of ['planner', 'designer', 'programmer', 'reviewer', 'viewer']) {
        await kit.seed('POST', `${P}/members`, { user_id: `user-${role}`, role });
        people[role] = [await bearer(`user-${role}`), true];
      }
      for (const [name, [headers, member]] of Object.entries(people)) {
        const denied = name === 'no token' ? 401 : 403;
        const request = (label, method, path, status, body) => kit.request(`${label} as ${name}`, { method, path: `${P}${path}`, status: member ? status : denied, headers, body });
        await request('cc status', 'GET', '/cc/status', 200);
        await request('cc send', 'POST', '/cc/send', ['owner', 'planner'].includes(name) ? 201 : 403, { target_kind: 'spec', target_id: 'S-1' });
        await request('cc sync', 'POST', '/cc/sync', 200);
        await request('events', 'GET', '/events?limit=2', 200);
        await request('events bad limit', 'GET', '/events?limit=x', 400);
      }
      await kit.dump('cc_links', 'SELECT * FROM cc_links ORDER BY created_at, id');
      await kit.dump('audit', "SELECT * FROM audit_log WHERE action LIKE 'cc.%' ORDER BY id");
    },
  },
];
