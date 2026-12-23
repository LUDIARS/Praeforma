// 担当07: Anatomia との突合 (/anatomia)、ドメイン定義の保存 (PUT /domain-definitions/:did)、Unity のシーン要件 (/unity-scene-specs)。
// Anatomia は代役。project の anatomia_repo の名前で振る舞いを変える。
import assert from 'node:assert/strict';
import { fakeUpstream, replyJson } from '../kit.mjs';

const LOCAL_USER = 'local-reviewer';
const GUID = '1234567890abcdef1234567890abcdef';
const DOMAIN_VIEW = { views: [
  { domain: 'Player', description: '主人公の状態', implementorCount: 3 },
  { domain: 'battle-core', description: null, implementorCount: 1.5 },
  { domain: 'battle-ui', description: 'Battle の画面' },
  { domain: 'economy', description: 'ショップと 通貨 を扱う', implementorCount: 'many' },
  { domain: 'プレイヤー入力', description: 5, implementorCount: 0 },
  { domain: 'inventory-a' }, { domain: 'inventory-b' }, { domain: 'inventory-c' }, { domain: 'inventory-d' }, { domain: 'inventory-e' }, { domain: 'Inventory-F' },
  { domain: '' }, { domain: 7 }, 'text', { description: '名前なし' },
] };
const SCENES = { stale: true, staleReasons: ['source revision changed', 3], scenes: [
  { id: 'scn-title', label: 'タイトル', kind: 'screen', origin: 'static-code', tombstone: false,
    sourceAnchor: { path: 'src/title.ts', startLine: 3, endLine: 40.7, detector: 'scene-class', reason: 'extends Scene' }, annotation: null },
  { id: 'scn-title', label: '二度目' },
  { id: 'scn-gone', label: 'Gone', tombstone: true },
  { id: 'scn-world', label: 'あ ワールド', kind: 'World Map', origin: 'route' },
  { id: 'scn-2d', label: 'Stage', kind: 'stage-2D', annotation: { label: '戦闘', description: '注釈の説明' } },
  { id: 'scn-registered', label: 'A 登録済み', kind: 'page' },
  { id: 'scn-deleted', label: 'バトル', kind: 'level' },
  { id: 'scn-other', label: 'ばとる', sourceAnchor: { path: '' } },
  'text', { label: 'id なし' }, { id: 'scn-plain' },
] };

/** 代役の Anatomia: /api/projects/<repo>/(domain-view|scenes) */
function anatomia(hooks) {
  return fakeUpstream(async (req, res) => {
    const m = /^\/api\/projects\/([^/]+)\/(domain-view|scenes)$/.exec(req.url);
    if (!m) return replyJson(res, 418, { url: req.url });
    const [repo, view] = [decodeURIComponent(m[1]), m[2]];
    if (repo === 'missing') return replyJson(res, 404, { error: 'not_found' });
    if (repo === 'broken') return replyJson(res, 500, { error: 'secret detail' });
    if (repo === 'html') { res.writeHead(200, { 'content-type': 'text/html' }); return res.end('<html>'); }
    if (repo === 'null') return replyJson(res, 200, null);
    if (repo === 'shape') return replyJson(res, 200, { views: {}, scenes: 'x' });
    if (repo === 'null-item') return replyJson(res, 200, { views: [null], scenes: [null] });
    if (repo === 'empty') return replyJson(res, 200, { views: [], scenes: [] });
    if (repo === 'race') await hooks.race();
    if (repo === 'cut') return req.socket.destroy();
    if (repo === 'moved') { res.writeHead(302, { location: `/api/projects/good/${view}` }); return res.end(); }
    if (repo === 'moved-away') { res.writeHead(302, { location: 'file:///etc/hostname' }); return res.end(); }
    return replyJson(res, 200, view === 'scenes' ? SCENES : DOMAIN_VIEW);
  });
}
const FAILURES = [['missing', 404], ['broken', 502], ['html', 502], ['null', 502], ['shape', 502], ['null-item', 500], ['cut', 502], ['moved-away', 502], ['a b', 400]];

async function project(kit, id, { repo = null, role = 'owner', user = LOCAL_USER, deleted = false } = {}) {
  await kit.db.query('INSERT INTO projects(id,name,org_id,owner_user_id,anatomia_repo,deleted_at) VALUES($1,$1,\'org\',$2,$3,$4)',
    [id, user, repo, deleted ? '2026-12-01T00:00:00Z' : null]);
  if (role) await kit.db.query('INSERT INTO project_members(id,project_id,user_id,role) VALUES($1,$2,$3,$4)', [`${id}-${user}`, id, user, role]);
  return `/api/projects/${id}`;
}
const setRepo = (kit, id, repo) => kit.db.query('UPDATE projects SET anatomia_repo=$1 WHERE id=$2', [repo, id]);

// 作成時刻は DB の now() (µs)、更新時刻はサーバの時計 (ms に切り捨て) で入る。同じ ms に作って更新すると更新のほうが前に見えるので、
// 直接作る行は 1 日前の時刻にして、更新されたか (dumps の touched) を時計の細かさに左右されずに見る
const PAST = 'created_at,updated_at';
const PAST_VALUES = "now() - interval '1 day',now() - interval '1 day'";

async function seedDomains(kit, pid, prefix = '') {
  const names = [['player', ' PLAYER '], ['core', 'Battle _ Core'], ['part', 'battle'], ['desc', '通貨'], ['jp', 'プレイヤー'], ['none', '該当なし'],
    ['many', 'inventory'], ['linked', 'player', 'Handmade'], ['blank', 'economy', '']];
  for (const [id, name, link = null] of names) {
    await kit.db.query(`INSERT INTO domains(id,project_id,name,anatomia_domain,${PAST}) VALUES($1,$2,$3,$4,${PAST_VALUES})`, [prefix + id, pid, name, link]);
  }
}

const dumps = async (kit) => {
  await kit.dump('domains', `SELECT id, project_id, anatomia_domain, definition_kind, definition_value, definition_scene_ids, definition_revision,
    updated_at > created_at AS touched FROM domains ORDER BY id`);
  await kit.dump('unity', 'SELECT * FROM unity_scene_specs ORDER BY project_id, scene_guid, spec_id');
  await kit.dump('audit', 'SELECT * FROM audit_log ORDER BY id');
};

/** /anatomia の 3 経路 */
async function matching(kit) {
  const P = await project(kit, 'match', { repo: 'LUDIARS/Good' });
  await seedDomains(kit, 'match');
  for (const [id, pid, scene, deleted] of [['l-reg', 'match', 'scn-registered', null], ['l-del', 'match', 'scn-deleted', '2026-12-01T00:00:00Z'], ['l-none', 'match', null, null]]) {
    await kit.db.query('INSERT INTO layouts(id,project_id,name,anatomia_scene_id,deleted_at) VALUES($1,$2,$1,$3,$4)', [id, pid, scene, deleted]);
  }
  const elsewhere = await project(kit, 'elsewhere', { repo: 'good' });
  await kit.db.query("INSERT INTO layouts(id,project_id,name,anatomia_scene_id) VALUES('l-else','elsewhere','x','scn-title')");
  const get = (label, path, status) => kit.request(label, { method: 'GET', path, status });
  const match = (label, base, status) => kit.request(label, { method: 'POST', path: `${base}/anatomia/match`, status });

  await get('domains', `${P}/anatomia/domains`, 200);
  await get('scenes', `${P}/anatomia/scene-proposals`, 200);
  await get('scenes of another project', `${elsewhere}/anatomia/scene-proposals`, 200);
  await get('domains without rows', `${elsewhere}/anatomia/domains`, 200);
  await kit.request('head domains', { method: 'HEAD', path: `${P}/anatomia/domains`, status: 200 });
  for (const [repo, status] of FAILURES) {
    await setRepo(kit, 'match', repo);
    await get(`domains ${repo}`, `${P}/anatomia/domains`, status);
    await get(`scenes ${repo}`, `${P}/anatomia/scene-proposals`, status);
    await match(`match ${repo}`, P, status);
  }
  for (const repo of ['empty', 'moved']) {
    await setRepo(kit, 'match', repo);
    await get(`domains ${repo}`, `${P}/anatomia/domains`, 200);
    await get(`scenes ${repo}`, `${P}/anatomia/scene-proposals`, 200);
  }
  for (const repo of [null, '']) {
    await setRepo(kit, 'match', repo);
    await get(`domains repo ${repo}`, `${P}/anatomia/domains`, 409);
    await get(`scenes repo ${repo}`, `${P}/anatomia/scene-proposals`, 409);
    await match(`match repo ${repo}`, P, 409);
  }
  await setRepo(kit, 'match', 'good');
  await match('match', P, 200);
  await match('match again', P, 200);
  await get('domains after match', `${P}/anatomia/domains`, 200);

  const deleted = await project(kit, 'match-deleted', { repo: 'good', deleted: true });
  await get('domains of a deleted project', `${deleted}/anatomia/domains`, 200);
  await match('match in a deleted project', deleted, 200);
  const viewer = await project(kit, 'match-viewer', { repo: 'good', role: 'viewer' });
  await get('domains as viewer', `${viewer}/anatomia/domains`, 200);
  await match('match as viewer', viewer, 403);
  await get('domains of an unknown project', '/api/projects/nowhere/anatomia/domains', 403);
  await get('scenes of an unknown project', '/api/projects/nowhere/anatomia/scene-proposals', 403);
}

/** PUT /domain-definitions/:did */
async function definitions(kit) {
  const D = await project(kit, 'def', { repo: 'good' });
  await project(kit, 'def-other', { repo: 'good' });
  for (const [id, pid, extra] of [['d-new', 'def', null], ['d-linked', 'def', 'Player'], ['d-other', 'def-other', null]]) {
    await kit.db.query(`INSERT INTO domains(id,project_id,name,anatomia_domain,${PAST}) VALUES($1,$2,$1,$3,${PAST_VALUES})`, [id, pid, extra]);
  }
  for (const [id, pid, deleted] of [['s1', 'def', null], ['s2', 'def', null], ['s-del', 'def', '2026-12-01T00:00:00Z'], ['s-other', 'def-other', null]]) {
    await kit.db.query('INSERT INTO layouts(id,project_id,name,deleted_at) VALUES($1,$2,$1,$3)', [id, pid, deleted]);
  }
  const base = { kind: 'core', value: ' 価値\n2 行目 ', sceneIds: ['s2', 's1'], anatomiaDomain: null, expectedRevision: 0 };
  const put = (label, body, status, { did = 'd-new', project: p = D, raw } = {}) => kit.request(`definition ${label}`,
    { method: 'PUT', path: `${p}/domain-definitions/${did}`, status, ...(raw === undefined ? { body } : { raw }) });

  // 本文の検査
  for (const [label, change] of Object.entries({
    'bad kind': { kind: 'x' }, 'blank value': { value: ' \u3000' }, 'long value': { value: 'x'.repeat(4001) }, 'value number': { value: 1 },
    'duplicate scene': { sceneIds: ['s1', 's1'] }, 'empty scene id': { sceneIds: [''] }, 'too many scenes': { sceneIds: Array.from({ length: 201 }, (_, i) => `x${i}`) },
    'empty anatomia': { anatomiaDomain: '' }, 'long anatomia': { anatomiaDomain: 'x'.repeat(121) }, 'negative revision': { expectedRevision: -1 },
    'fraction revision': { expectedRevision: 0.5 }, 'huge revision': { expectedRevision: 2147483647 }, 'unknown keys': { extra: 1, other: 2, sceneIds: ['s1', 's1'] },
  })) await put(label, { ...base, ...change }, 400);
  await put('missing keys', {}, 400);
  await put('null', null, 400);
  await put('list', [], 400);
  await put('not json', null, 400, { raw: '{' });
  await put('empty body', null, 400, { raw: '' });

  // 確かめる順: 版 → 場面 → 種類 → 目録
  await put('unknown domain', base, 404, { did: 'nowhere' });
  await put('domain of another project', base, 404, { did: 'd-other' });
  await put('revision before scene', { ...base, expectedRevision: 1, sceneIds: ['s-del'] }, 409);
  for (const scene of ['s-del', 's-other', 'nowhere', 'nul\u0000']) {
    await put(`scene ${JSON.stringify(scene)}`, { ...base, sceneIds: ['s1', scene], anatomiaDomain: 'nowhere' }, scene.includes('\u0000') ? 500 : 400);
  }
  await put('link before definition', { ...base, anatomiaDomain: 'Player' }, 409);
  await put('keep the link before definition', { ...base, anatomiaDomain: 'Player' }, 200, { did: 'd-linked' });
  await put('value with nul', { ...base, value: 'a\u0000b' }, 500);
  await put('first save', base, 200);
  await put('same revision again', base, 409);
  for (const [repo, status] of FAILURES) {
    await setRepo(kit, 'def', repo);
    await put(`catalog ${repo}`, { ...base, anatomiaDomain: 'Player', expectedRevision: 1 }, status);
  }
  for (const repo of [null, '']) {
    await setRepo(kit, 'def', repo);
    await put(`catalog repo ${repo}`, { ...base, anatomiaDomain: 'Player', expectedRevision: 1 }, 409);
  }
  await put('no link without a repo', { ...base, kind: 'business', sceneIds: [], expectedRevision: 1 }, 200);
  await setRepo(kit, 'def', 'good');
  await put('name not in the catalog', { ...base, anatomiaDomain: 'player', expectedRevision: 2 }, 400);
  await put('link', { ...base, anatomiaDomain: 'プレイヤー入力', expectedRevision: 2 }, 200);
  await put('unlink with exponent revision', null, 200, { raw: '{"kind":"core","value":"v","sceneIds":["s1"],"anatomiaDomain":null,"expectedRevision":3e0}' });

  // 目録を待つ間に版が進んだ・場面が消えたとき: 保存の SQL が止める
  await setRepo(kit, 'def', 'race');
  kit.setup.hooks.race = () => kit.db.query("UPDATE domains SET definition_revision=9 WHERE id='d-new'");
  await put('revision moved while waiting', { ...base, anatomiaDomain: 'Player', expectedRevision: 4 }, 409);
  kit.setup.hooks.race = () => kit.db.query("UPDATE layouts SET deleted_at=now() WHERE id='s2'");
  await put('scene removed while waiting', { ...base, anatomiaDomain: 'Player', expectedRevision: 9 }, 409);
  await kit.db.query("UPDATE layouts SET deleted_at=NULL WHERE id='s2'");
  await kit.db.query('UPDATE domains SET definition_revision=2147483646 WHERE id=\'d-new\'');
  await put('last revision', { ...base, expectedRevision: 2147483646 }, 200);
  await kit.request('definitions list', { method: 'GET', path: `${D}/domain-definitions`, status: 200 });

  await put('empty project', base, 403, { project: '/api/projects/nowhere' });
  const viewer = await project(kit, 'def-viewer', { role: 'designer' });
  await put('as designer', null, 403, { project: viewer, raw: '{' });
  const deleted = await project(kit, 'def-deleted', { deleted: true });
  await kit.db.query(`INSERT INTO domains(id,project_id,name,${PAST}) VALUES('d-deleted','def-deleted','x',${PAST_VALUES})`);
  await put('in a deleted project', { ...base, sceneIds: [] }, 200, { project: deleted, did: 'd-deleted' });
}

async function seedRequirements(kit, pid, prefix = '') {
  const measurement = { id: 'm1', subject: ' 起動 ', metric: '時間', unit: 'ms', method: '実機', period: '7 日', target: '200 以下',
    observed: { value: 180.5, unit: 'ms', observedAt: '2026-12-01', ref: '計測の記録' } };
  const contract = { id: 'c1', subject: '達成', condition: '5 回', judgement: '数える', reward: { content: 'バッジ', amount: 1.5, unit: '個' }, grantTiming: '直後', exceptions: '重複なし' };
  const bare = { id: 'm2', subject: '', metric: 'Clicks', unit: 'click', method: '', period: '', target: '', observed: null };
  const rows = [
    ['a', 'S-2', '起動', '説明', 3, [measurement, bare, { ...bare, id: 'm3', observed: { value: 0, unit: 'click', observedAt: null, ref: 'r' } }],
      [contract, { ...contract, id: 'c2', subject: '', reward: { content: '', amount: null, unit: null }, exceptions: '' },
        { ...contract, id: 'c3', reward: { content: '', amount: 0, unit: '' } }]],
    ['b', 'S-1', '説明なし', null, 1, [], []],
    ['c', 'S-3', '登録しない', null, 1, [], []],
  ];
  for (const [id, code, title, description, version, measurements, contracts] of rows) {
    await kit.db.query(`INSERT INTO specs(id,project_id,code,title,description,version,created_by,measurements,contracts) VALUES($1,$2,$3,$4,$5,$6,'u',$7,$8)`,
      [prefix + id, pid, code, title, description, version, JSON.stringify(measurements), JSON.stringify(contracts)]);
  }
  await kit.db.query(`INSERT INTO specs(id,project_id,code,title,created_by,deleted_at) VALUES($1,$2,'S-9','削除済み','u','2026-12-01T00:00:00Z')`, [`${prefix}gone`, pid]);
  for (const [id, ordinal, text, level, expression, kind, enabled] of [['x2', 1, '後', 'assertion', 'hp > 0', 'negative', false], ['x1', 0, '先', 'manual', null, 'positive', true],
    ['x3', 1, '式が空', 'event', '', 'positive', true]]) {
    await kit.db.query('INSERT INTO spec_acceptance(id,spec_id,ordinal,text,level,expression,kind,enabled) VALUES($1,$2,$3,$4,$5,$6,$7,$8)',
      [prefix + id, `${prefix}a`, ordinal, text, level, expression, kind, enabled]);
  }
  for (const [i, id] of ['f1', 'f2', 'f3', 'done', 'rejected'].entries()) {
    await kit.db.query(`INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by,created_at,implementation_state) VALUES($1,$2,$3,'pf',$1,'u',$4,$5)`,
      [prefix + id, pid, `断片 ${id}`, id === 'f3' ? '2026-12-01T00:00:01Z' : `2026-12-01T00:00:0${i}Z`, i % 2 ? 'implemented' : 'unverified']);
  }
  await kit.db.query(`INSERT INTO spec_reconstructions(id,project_id,payload,confirmed_version) VALUES($1,$2,'{}','0.1.0')`, [`${prefix}r`, pid]);
  await kit.db.query(`INSERT INTO spec_reconstruction_fragments(fragment_id,reconstruction_id,disposition) VALUES($1,$3,'integrated'),($2,$3,'rejected')`, [`${prefix}done`, `${prefix}rejected`, `${prefix}r`]);
  const log = (id, revision, payload) => kit.db.query(`INSERT INTO spec_version_logs(id,project_id,version,revision,kind,payload,created_at) VALUES($1,$2,$1,$3,'reconstruction',$4,'2026-12-01')`,
    [prefix + id, pid, revision, JSON.stringify(payload)]);
  await log('log2', 1002, { changes: [{ id: `${prefix}a`, after: { fragmentIds: [`${prefix}done`, `${prefix}done`, `${prefix}rejected`, 'nowhere'] } }, { after: {} }, { id: `${prefix}b` }] });
  await log('log1', 1001, { changes: [{ id: `${prefix}a`, after: { fragmentIds: [] } }] });
  await log('log3', 1003, { deferred: [] });
}

/** Packages/jp.ludiars.praeforma/Editor/Api/SceneRequirementsApi.cs と同じ形の要求。auth は Authorization (個人用では付けない) */
function unityClient(kit, base, auth = {}) {
  const send = (label, method, suffix, status, body) => kit.request(`unity ${label}`, {
    method, path: `${base}/unity-scene-specs/${suffix}`, status,
    headers: { accept: 'application/json', ...auth, origin: method === 'GET' ? undefined : `http://127.0.0.1:${kit.targetPort}`,
      'content-type': body === undefined ? undefined : 'application/json; charset=utf-8' },
    ...(body === undefined ? {} : { raw: JSON.stringify({ scenePath: body }) }),
  });
  return {
    read: (label, status = 200, { guid = GUID, offset = 0 } = {}) => send(label, 'GET', `${guid}?limit=50&offset=${offset}`, status),
    bind: (label, id, scenePath, status = 200, guid = GUID) => send(label, 'PUT', `${guid}/${encodeURIComponent(id)}`, status, scenePath),
    unbind: (label, id, status = 200, guid = GUID) => send(label, 'DELETE', `${guid}/${encodeURIComponent(id)}`, status),
  };
}

async function unity(kit) {
  const U = await project(kit, 'unity');
  await seedRequirements(kit, 'unity');
  await project(kit, 'unity-other');
  await kit.db.query("INSERT INTO specs(id,project_id,code,title,created_by) VALUES('foreign','unity-other','S-1','x','u')");
  const editor = unityClient(kit, U);
  await editor.read('empty scene');
  await editor.bind('bind', 'a', 'Assets/シーン/メイン.unity');
  await editor.bind('bind again', 'a', 'Assets/シーン/メイン.unity');
  await editor.bind('renamed', 'a', 'Assets/Renamed.unity');
  await editor.bind('second', 'b', 'Packages/x/Second.unity');
  await editor.bind('other scene', 'c', 'Assets/Other.unity', 200, 'f'.repeat(32));
  const page = JSON.parse((await editor.read('bound')).body);
  assert.deepEqual(page.specs.map((spec) => spec.id), ['b', 'a']);
  await editor.bind('unknown spec', 'nowhere', 'Assets/a.unity', 404);
  await editor.bind('foreign spec', 'foreign', 'Assets/a.unity', 404);
  await editor.bind('deleted spec', 'gone', 'Assets/a.unity', 404);
  await editor.bind('nul in the spec id', 'a\u0000b', 'Assets/a.unity', 500);
  await editor.unbind('nul in the spec id to remove', 'a\u0000b', 500);

  // ページ送り
  const get = (label, query, status, guid = GUID) => kit.request(`scene ${label}`, { method: 'GET', path: `${U}/unity-scene-specs/${guid}${query}`, status });
  for (const query of ['?limit=1', '?limit=2&offset=1', '?limit=3', '?limit=1&offset=2', '?limit=1e0&offset=0x1', '?limit=999', '?limit=&offset=', '?limit=1&limit=2',
    '?offset=9007199254740991', '?offset=-0']) await get(query, query, 200);
  for (const query of ['?limit=1.5', '?offset=0.5', '?offset=9007199254740992', '?limit=0', '?limit=-1', '?limit=x', '?offset=-1', '?offset=Infinity', '?offset=x']) await get(query, query, 400);
  // GUID
  await get('upper case guid', '', 200, GUID.toUpperCase());
  for (const guid of ['0'.repeat(32), GUID.slice(1), `${GUID}0`, `g${GUID.slice(1)}`, `%31${GUID.slice(1)}0`]) await get(`guid ${guid}`, '', 400, guid);
  await get('escaped guid', '', 200, `%31${GUID.slice(1)}`);
  await get('page before guid', '?limit=1.5', 400, 'x');

  // 本文とパスの検査
  const put = (label, step, status, path = `${U}/unity-scene-specs/${GUID}/b`) => kit.request(`bind ${label}`, { method: 'PUT', path, status, ...step });
  for (const path of ['Assets/a.unity', 'assets/A.UNITY', 'PACKAGES/p/x.Unity', 'Assets/a b/...unity', 'Assets/ .unity', `Assets/${'あ'.repeat(1011)}.unity`, 'Assets/a\u007f.unity', 'Assets/a?.unity',
    'Assets/a.unity.unity', 'Assets/\ud800.unity']) await put(JSON.stringify(path).slice(0, 40), { body: { scenePath: path } }, 200);
  for (const path of ['', 'a.unity', 'Assets/.unity', 'Assets/a.unity/', 'Assets//a.unity', 'Assets/./a.unity', 'Assets/../a.unity', 'Assets/x/..', 'Assets\\a.unity', 'Assets/b\\a.unity', '/Assets/a.unity',
    'Assets/a.unity ', 'Assets/a.scene', 'Asset/a.unity', 'Assets/a\n.unity', 'Assets/a\u0000.unity', 'Assets/a\u001f.unity', 'Assets/a\u2028.unity', 'Assets/a\u2029.unity', 'A\u017fsets/a.unity', 'Pac\u212aages/a.unity',
    `Assets/${'あ'.repeat(1012)}.unity`, null, 1, ['Assets/a.unity']]) await put(JSON.stringify(path).slice(0, 40), { body: { scenePath: path } }, 400);
  await put('unknown key', { body: { scenePath: 'Assets/a.unity', extra: 1 } }, 400);
  await put('missing key', { body: {} }, 400);
  await put('null', { body: null }, 400);
  await put('list', { body: [] }, 400);
  await put('not json', { raw: '{' }, 400);
  await put('empty', { raw: '' }, 400);
  await put('path before guid', { body: { scenePath: 'x' } }, 400, `${U}/unity-scene-specs/x/b`);
  await put('guid before spec', { body: { scenePath: 'Assets/a.unity' } }, 400, `${U}/unity-scene-specs/x/nowhere`);
  // 8192 バイトちょうどは読む (中身の検査で 400)、超えると 500
  const sized = (bytes) => ({ raw: `{"scenePath":"${'x'.repeat(bytes - 16)}"}` });
  assert.equal(sized(8192).raw.length, 8192);
  await put('8192 bytes', sized(8192), 400);
  await put('8193 bytes', sized(8193), 500);
  await put('8193 bytes to an unknown project', sized(8193), 403, `/api/projects/nowhere/unity-scene-specs/${GUID}/b`);
  await kit.request('unbind with 8193 bytes', { method: 'DELETE', path: `${U}/unity-scene-specs/${GUID}/b`, status: 500, ...sized(8193),
    // Node の http は DELETE の本文の長さを自分では付けない
    headers: { 'content-length': '8193' } });

  await editor.unbind('unbind', 'b');
  await editor.unbind('unbind again', 'b');
  await editor.unbind('unbind unknown', 'nowhere');
  await editor.unbind('unbind bad guid', 'a', 400, 'x');
  await kit.request('unbind without origin', { method: 'DELETE', path: `${U}/unity-scene-specs/${GUID}/a`, status: 403, headers: { origin: undefined } });
  await editor.read('after unbind');

  // 登録した仕様が消えた・保存済みの計測が壊れているとき
  await editor.bind('bind before break', 'b', 'Assets/a.unity');
  await kit.db.query("UPDATE specs SET deleted_at=now() WHERE id='b'");
  await editor.read('deleted after bind');
  await kit.db.query(`UPDATE specs SET measurements='[{"id":"x"}]' WHERE id='c'`);
  await editor.read('broken elsewhere');
  await editor.read('broken terms', 500, { guid: 'f'.repeat(32) });
  for (const [label, value, status] of [['terms as text', '"[]"', 200], ['terms null text', '"null"', 500], ['terms json null', 'null', 200], ['terms object', '{}', 500], ['terms bad text', '"{"', 500]]) {
    await kit.db.query("UPDATE specs SET measurements=$1 WHERE id='c'", [value]);
    await editor.read(label, status, { guid: 'f'.repeat(32) });
  }
  await kit.db.query("INSERT INTO spec_version_logs(id,project_id,version,revision,kind,payload,created_at) VALUES('bad-log','unity','x',2000,'reconstruction','null','2026-12-01')");
  await editor.read('broken log', 500);
  await kit.db.query("DELETE FROM spec_version_logs WHERE id='bad-log'");

  const deleted = unityClient(kit, await project(kit, 'unity-deleted', { deleted: true }));
  await deleted.read('deleted project', 404);
  await deleted.bind('deleted project bind', 'a', 'x', 404);
  const reviewer = unityClient(kit, await project(kit, 'unity-reviewer', { role: 'reviewer' }));
  await reviewer.read('as reviewer');
  await reviewer.bind('bind as reviewer', 'a', 'x', 403);
  await reviewer.unbind('unbind as reviewer', 'a', 403);
  const unknown = unityClient(kit, '/api/projects/nowhere');
  await unknown.read('unknown project', 403);
}

/** 複数人モード: token 無し・メンバーでない人・足りない role・足りる role */
async function multiUser(kit) {
  const bearer = async (...args) => ({ authorization: `Bearer ${await kit.cernere.token(...args)}` });
  const people = {
    'no token': [{}, null], outsider: [await bearer('user-outsider'), null],
    owner: [await bearer('user-owner', { displayName: 'オーナー', projectKey: 'praeforma' }), 'owner'],
    planner: [await bearer('user-planner'), 'planner'], designer: [await bearer('user-designer'), 'designer'], programmer: [await bearer('user-programmer'), 'programmer'],
    reviewer: [await bearer('user-reviewer'), 'reviewer'], viewer: [await bearer('user-viewer'), 'viewer'],
  };
  const P = await project(kit, 'team', { repo: 'good', role: null, user: 'user-owner' });
  for (const [name, [, role]] of Object.entries(people)) {
    if (role) await kit.db.query('INSERT INTO project_members(id,project_id,user_id,role) VALUES($1,\'team\',$2,$1)', [role, `user-${name}`]);
  }
  await seedDomains(kit, 'team');
  await seedRequirements(kit, 'team');
  let revision = 0;
  for (const [name, [headers, role]] of Object.entries(people)) {
    const denied = name === 'no token' ? 401 : role ? null : 403;
    const read = denied ?? 200;
    const write = denied ?? (['owner', 'planner'].includes(role) ? 200 : 403);
    const step = (label, method, path, status, body) => kit.request(`${name}: ${label}`, { method, path: `${P}${path}`, status, headers, body });
    await step('domains', 'GET', '/anatomia/domains', read);
    await step('scenes', 'GET', '/anatomia/scene-proposals', read);
    await step('match', 'POST', '/anatomia/match', write);
    await step('definition', 'PUT', '/domain-definitions/player', write, { kind: 'core', value: name, sceneIds: [], anatomiaDomain: 'Player', expectedRevision: revision });
    if (write === 200) revision += 1;
    // Unity のエディタが Authorization 付きで送る形
    const editor = unityClient(kit, P, headers);
    await editor.bind(`bind ${name}`, 'a', `Assets/${name}.unity`, write);
    await editor.read(`read ${name}`, read);
    await editor.unbind(`unbind ${name}`, 'c', write);
  }
  assert.equal(revision, 2);
}

const suite = (name, run, { configured = true, ...rest } = {}) => ({
  name,
  ...rest,
  async setup() {
    const hooks = {};
    const upstream = await anatomia(hooks);
    return { upstream, hooks, cleanup: upstream.close, replace: new Map([[upstream.url, '<anatomia>']]), env: configured ? { PRAEFORMA_ANATOMIA_URL: `${upstream.url}/` } : {} };
  },
  async run(kit) {
    await run(kit);
    await dumps(kit);
    kit.record('anatomia received', kit.setup.upstream.requests);
  },
});

export default [
  suite('07-anatomia-match', matching),
  suite('07-anatomia-definitions', definitions),
  suite('07-anatomia-unity', unity),
  suite('07-anatomia-unconfigured', async (kit) => {
    const P = await project(kit, 'plain', { repo: 'good' });
    await kit.db.query(`INSERT INTO domains(id,project_id,name,definition_kind,${PAST}) VALUES('d','plain','d','core',${PAST_VALUES})`);
    await kit.request('domains', { method: 'GET', path: `${P}/anatomia/domains`, status: 503 });
    await kit.request('scenes', { method: 'GET', path: `${P}/anatomia/scene-proposals`, status: 503 });
    await kit.request('match', { method: 'POST', path: `${P}/anatomia/match`, status: 503 });
    const body = { kind: 'core', value: 'v', sceneIds: [], anatomiaDomain: 'Player', expectedRevision: 0 };
    await kit.request('definition with a link', { method: 'PUT', path: `${P}/domain-definitions/d`, status: 503, body });
    await kit.request('definition without a link', { method: 'PUT', path: `${P}/domain-definitions/d`, status: 200, body: { ...body, anatomiaDomain: null } });
  }, { configured: false }),
  suite('07-anatomia-multi-user', multiUser, { multiUser: true }),
];
