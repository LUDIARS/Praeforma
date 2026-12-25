// 担当01: projects / members の書き込み (routes/projects.ts) と、複数人モードの認証。
//   01-projects-local       個人用モード (Node・C++ 直・転送)
//   01-projects-multi-user  複数人モード: token の検証、owner だけが変えられること、audit の利用者
// 移し済みの経路の role は 01-roles.mjs で確かめる。
import assert from 'node:assert/strict';
import { send as sendTo } from '../lib.mjs';

const NAMES = {
  body200: '名'.repeat(200),
  emoji100: '😀'.repeat(100), // UTF-16 で 200
  emoji101: '😀'.repeat(101),
};

function helpers(kit, defaults = {}) {
  const call = (method) => (label, path, status, body, options = {}) => kit.request(label, {
    method, path, status, ...(body === undefined ? {} : { body }), ...options, headers: { ...defaults, ...options.headers } });
  return { get: call('GET'), post: call('POST'), patch: call('PATCH'), put: call('PUT'), del: call('DELETE') };
}

const read = (res) => JSON.parse(res.body);

async function dumpAll(kit) {
  await kit.dump('projects', 'SELECT * FROM projects ORDER BY created_at, id');
  await kit.dump('project_members', 'SELECT * FROM project_members ORDER BY joined_at, id');
  await kit.dump('audit_log', 'SELECT * FROM audit_log ORDER BY id');
}

async function localProjects(kit) {
  const { get, post, patch, put, del } = helpers(kit);
  const base = '/api/projects';

  // 作成
  const minimal = read(await post('create minimal', base, 201, { name: 'Min', org_id: 'org' })).project;
  const full = read(await post('create full', base, 201, { org_id: 'チーム', platforms: ['web', 'ios', ''], description: '説明\n2 行目 "引用"', name: 'Full', extra: 1, id: 'mine', owner_user_id: 'other' })).project;
  await post('create null description, no platforms', base, 201, { name: 'Null', org_id: 'org', description: null, platforms: [] });
  await post('create empty description', base, 201, { name: ' ', org_id: ' ', description: '' });
  await post('create name 200', base, 201, { name: NAMES.body200, org_id: 'org', description: 'd'.repeat(2000) });
  await post('create emoji 200 units', base, 201, { name: NAMES.emoji100, org_id: 'org' });
  await post('create emoji 202 units', base, 400, { name: NAMES.emoji101, org_id: 'org' });
  await post('create same name', base, 201, { name: 'Min', org_id: 'org' });
  await post('create duplicate keys', base, 201, undefined, { raw: '{"name":"first","org_id":"org","name":"後の値"}' });
  await post('create control character', base, 201, { name: 'a\u0001\tb', org_id: 'org' });
  await post('create with NUL', base, 400, { name: 'a\u0000b', org_id: 'org' });
  await post('create with NUL in platforms', base, 400, { name: 'x', org_id: 'org', platforms: ['a\u0000b'] });
  await post('create numbers in platforms', base, 400, { name: 'x', org_id: 'org', platforms: ['web', 1, null] });
  await post('create all wrong', base, 400, { name: '', org_id: '', description: 'd'.repeat(2001), platforms: 'web' });
  await post('create wrong types', base, 400, { name: 1, org_id: null, description: [], platforms: {} });
  await post('create null platforms', base, 400, { name: 'x', org_id: 'org', platforms: null });
  await post('create empty object', base, 400, {});
  await post('create array', base, 400, []);
  await post('create null', base, 400, undefined, { raw: 'null' });
  await post('create not json', base, 400, undefined, { raw: 'name=x' });
  await post('create no body', base, 400);
  await post('create without content type', base, 201, undefined, { raw: '{"name":"NoType","org_id":"org"}', headers: { 'content-type': undefined } });
  await post('create without origin', base, 403, { name: 'x', org_id: 'org' }, { headers: { origin: undefined } });
  await post('create from another origin', base, 403, { name: 'x', org_id: 'org' }, { headers: { origin: 'https://evil.example.test' } });
  await post('create trailing slash', `${base}/`, 404, { name: 'x', org_id: 'org' });
  await put('put collection', base, 404, {});
  await get('list', `${base}?limit=200`, 200);

  // 更新
  const M = `${base}/${minimal.id}`;
  await patch('update nothing', M, 200, {});
  await patch('update unknown key', M, 200, { org_id: 'moved', owner_user_id: 'other' });
  await patch('update name', M, 200, { name: '改名' });
  await patch('update every field, other key order', M, 200, { anatomia_repo: 'LUDIARS/Praeforma', platforms: ['ios', '日本語'], default_layout_id: 'missing-layout', description: '説明', name: 'All' });
  await patch('update empty values', M, 200, { description: '', platforms: [], default_layout_id: '' });
  await patch('update nulls', M, 200, { description: null, default_layout_id: null, anatomia_repo: null });
  await patch('update repo folder', M, 200, { anatomia_repo: 'a.b_c-d' });
  for (const repo of ['', '.hidden', 'a/b/c', 'a//b', 'あ/b', 'a b', 'a\n', 'https://x.example.test/a']) await patch(`update bad repo ${JSON.stringify(repo)}`, M, 400, { anatomia_repo: repo });
  await patch('update all wrong', M, 400, { name: '', description: 'd'.repeat(2001), platforms: [1], default_layout_id: 1, anatomia_repo: '-' });
  await patch('update null name and platforms', M, 400, { name: null, platforms: null });
  await patch('update name too long', M, 400, { name: 'n'.repeat(201) });
  await patch('update with NUL', M, 400, { name: 'a\u0000b' });
  await patch('update array', M, 400, [1]);
  await patch('update not json', M, 400, undefined, { raw: '{' });
  await patch('update no body', M, 400);
  await patch('update missing project', `${base}/missing`, 403, { name: 'x' });
  await patch('update missing project, bad body', `${base}/missing`, 403, { name: '' });
  await put('put project', M, 404, { name: 'x' });
  await get('project after updates', M, 200);

  // メンバー
  const members = `${M}/members`;
  const added = read(await post('add member', members, 201, { user_id: 'user-a', role: 'viewer', display_name: '山田 太郎' })).member;
  await post('add member again', members, 409, { user_id: 'user-a', role: 'owner' });
  await post('add member again, bad role', members, 400, { user_id: 'user-a', role: 'admin' });
  await post('add member no display name', members, 201, { user_id: 'user-b', role: 'planner', extra: true });
  await post('add member null display name', members, 201, { user_id: 'user-c', role: 'designer', display_name: null });
  await post('add member empty display name', members, 201, { user_id: 'ユーザ d', role: 'programmer', display_name: '' });
  await post('add member 200', members, 201, { user_id: 'user-e', role: 'reviewer', display_name: '名'.repeat(200) });
  await post('add second owner', members, 201, { user_id: 'user-f', role: 'owner' });
  await post('add self', members, 409, { user_id: 'local-reviewer', role: 'viewer' });
  await post('add member bad', members, 400, { user_id: '', role: 'Owner', display_name: 'n'.repeat(201) });
  await post('add member wrong types', members, 400, { user_id: 1, role: null, display_name: 2 });
  await post('add member empty', members, 400, {});
  await post('add member not json', members, 400, undefined, { raw: '' });
  await post('add member with NUL', members, 400, { user_id: 'user-a\u0000', role: 'viewer' });
  await patch('change role with NUL in the path', `${members}/${added.id}%00x`, 400, { role: 'viewer' });
  await get('NUL at the end of the project id', `${M}%00`, 400);
  await patch('space at the end of the project id', `${M}%20`, 403, { name: 'x' });
  await patch('NUL in the project id', `${M}%00x`, 400, { name: 'x' });
  await post('add member missing project', `${base}/missing/members`, 403, { user_id: 'u', role: 'viewer' });
  await get('members', members, 200);

  const other = read(await post('add member to another project', `${base}/${full.id}/members`, 201, { user_id: 'user-a', role: 'viewer' })).member;
  await patch('change role', `${members}/${added.id}`, 200, { role: 'designer', user_id: 'ignored' });
  await patch('change to the same role', `${members}/${added.id}`, 200, { role: 'designer' });
  await patch('change role bad', `${members}/${added.id}`, 400, { role: 'x' });
  await patch('change role empty', `${members}/${added.id}`, 400, {});
  await patch('change role of missing', `${members}/missing`, 404, { role: 'viewer' });
  await patch('change role of missing, bad body', `${members}/missing`, 400, { role: 1 });
  await patch('change role by user id', `${members}/user-a`, 404, { role: 'viewer' });
  await patch('change role in another project', `${members}/${other.id}`, 404, { role: 'owner' });
  await del('remove member of another project', `${members}/${other.id}`, 404);
  await del('remove missing', `${members}/missing`, 404);
  await del('remove member', `${members}/${added.id}`, 200);
  await del('remove member again', `${members}/${added.id}`, 404);
  await post('add removed member again', members, 201, { user_id: 'user-a', role: 'reviewer' });
  await get('member by id is not a route', `${members}/${added.id}`, 200, undefined); // 個人用モードは SPA の画面が返る
  await get('members after', members, 200);

  // 自分の役割を落とすと、次から変えられない
  const F = `${base}/${full.id}`;
  const self = read(await get('members of the other project', `${F}/members`, 200)).items.find((m) => m.userId === 'local-reviewer');
  await patch('demote self', `${F}/members/${self.id}`, 200, { role: 'planner' });
  await patch('update as planner', F, 403, { name: 'x' });
  await del('delete as planner', F, 403);
  await post('add member as planner', `${F}/members`, 403, { user_id: 'z', role: 'viewer' });
  await patch('promote self as planner', `${F}/members/${self.id}`, 403, { role: 'owner' });
  await del('remove self as planner', `${F}/members/${self.id}`, 403);
  await get('project as planner', F, 200);

  // 削除 (印だけ)
  await del('delete', M, 200);
  await get('project after delete', M, 200);
  await get('members after delete', members, 200);
  await get('list after delete', `${base}?limit=200`, 200);
  await patch('update after delete', M, 200, { name: '削除後' });
  await post('add member after delete', members, 201, { user_id: 'late', role: 'viewer' });
  await post('create domain after delete', `${M}/domains`, 201, { name: 'late' });
  await del('delete again', M, 200);
  await del('delete with a body', M, 200, undefined, { raw: '{"any":1}', headers: { 'content-length': '9' } });
  await del('delete missing', `${base}/missing`, 403);

  // 最後の owner が自分を外すと、読むこともできない
  const mine = read(await get('members before leaving', members, 200)).items.find((m) => m.userId === 'local-reviewer');
  await del('leave', `${members}/${mine.id}`, 200);
  await get('project after leaving', M, 403);
  await del('delete after leaving', M, 403);
  await dumpAll(kit);
}

async function multiUserProjects(kit) {
  const bearer = async (...args) => ({ authorization: `Bearer ${await kit.cernere.token(...args)}` });
  const owner = await bearer('user-owner', { displayName: 'オーナー', projectKey: 'praeforma', role: 'admin' });
  const nameless = await bearer('user-nameless');
  const outsider = await bearer('user-outsider', { displayName: '外の人', role: 'admin' });
  const { get, post, patch, del } = helpers(kit);
  const base = '/api/projects';
  const create = { name: 'Team', org_id: 'org' };
  const inAnHour = new Date(Date.now() + 3_600_000);

  // token の検証。書き込みは本文より先に見る
  const later = (seconds) => new Date(Date.now() + seconds * 1000);
  const rejected = {
    'no header': {},
    'empty bearer': { authorization: 'Bearer ' },
    'only the scheme': { authorization: 'Bearer' },
    basic: { authorization: 'Basic eDp5' },
    'not paseto': { authorization: 'Bearer eyJhbGciOiJub25lIn0.e30.' },
    'local purpose': { authorization: 'Bearer v4.local.AAAA' },
    garbage: { authorization: 'Bearer v4.public.AAAA' },
    truncated: { authorization: owner.authorization.slice(0, -4) },
    'extra section': { authorization: `${owner.authorization}.AAAA.AAAA` },
    'foreign key': { authorization: `Bearer ${await kit.cernere.foreignToken('user-owner')}` },
    'other audience': await bearer('user-owner', {}, { audience: 'https://other.example.test' }),
    'no audience': await bearer('user-owner', {}, { audience: undefined }),
    expired: await bearer('user-owner', { exp: '2020-01-01T00:00:00.000Z' }, { expiresIn: undefined }),
    'exp is a number': await bearer('user-owner', { exp: 4_102_444_800 }, { expiresIn: undefined }),
    'exp is not a date': await bearer('user-owner', { exp: 'tomorrow' }, { expiresIn: undefined }),
    'issued in the future': await bearer('user-owner', {}, { now: inAnHour }),
    'issued 60 seconds ahead': await bearer('user-owner', {}, { now: later(60) }),
    'not active yet': await bearer('user-owner', {}, { notBefore: '1h' }),
    'active in 60 seconds': await bearer('user-owner', { nbf: later(60).toISOString() }),
    // 時計のずれを許すのは発行の時刻だけ。期限は 1 秒でも過ぎていれば断る
    'expired a second ago': await bearer('user-owner', { exp: later(-1).toISOString() }, { expiresIn: undefined }),
    'service kind': await bearer('user-owner', { kind: 'service' }),
    'no kind': await bearer('user-owner', { kind: undefined }),
    'empty subject': await bearer(''),
    'no subject': await bearer(undefined),
    'subject is a number': await bearer(7),
    'issuer is a number': await bearer('user-owner', { iss: 1 }),
  };
  for (const [label, headers] of Object.entries(rejected)) {
    await get(`me: ${label}`, '/api/auth/me', 401, undefined, { headers });
    await post(`create: ${label}`, base, 401, undefined, { raw: 'not json', headers });
  }
  const accepted = {
    'lower case scheme': { authorization: owner.authorization.replace('Bearer ', 'bearer ') },
    'spaces around': { authorization: owner.authorization.replace('Bearer ', 'BEARER    ') },
    'no expiry': await bearer('user-owner', {}, { expiresIn: undefined }),
    'no issued-at': await bearer('user-owner', {}, { iat: false }),
    // Cernere の時計が少し進んでいても、出したばかりの token を断らない (10 秒まで)
    'issued 8 seconds ahead': await bearer('user-owner', {}, { now: later(8) }),
    'active in 8 seconds': await bearer('user-owner', { nbf: later(8).toISOString() }),
    footer: await bearer('user-owner', {}, { footer: 'kid:k1' }),
    'claims of other types': await bearer('user-owner', { role: 3, displayName: { a: 1 }, projectKey: null }),
    'empty strings': await bearer('user-owner', { role: '', displayName: '', projectKey: '' }),
    'unknown claims': await bearer('user-owner', { jti: 5, nested: { deep: [1, 2, { x: null }] } }),
  };
  for (const [label, headers] of Object.entries(accepted)) await get(`me: ${label}`, '/api/auth/me', 200, undefined, { headers });

  // 作成は認証だけ。token の role (admin・general) は project の役割に効かない
  const team = read(await post('create as owner', base, 201, create, { headers: owner })).project;
  const quiet = read(await post('create without a display name', base, 201, { ...create, name: 'Quiet' }, { headers: nameless })).project;
  await post('create with an empty display name', base, 201, { ...create, name: 'Empty name' }, { headers: accepted['empty strings'] });
  await post('create bad body', base, 400, {}, { headers: owner });
  await post('create without origin', base, 201, { ...create, name: 'No origin' }, { headers: { ...owner, origin: undefined } });
  await post('create from anywhere', base, 201, { ...create, name: 'Anywhere' }, { headers: { ...owner, origin: 'https://anywhere.example.test' } });
  for (const [label, headers] of Object.entries({ owner, nameless, outsider })) await get(`list as ${label}`, base, 200, undefined, { headers });

  // 役割ごと。viewer から planner までは読めるだけ
  const T = `${base}/${team.id}`;
  const roles = ['planner', 'designer', 'programmer', 'reviewer', 'viewer'];
  const member = {};
  for (const role of roles) member[role] = read(await post(`add ${role}`, `${T}/members`, 201, { user_id: `user-${role}`, role }, { headers: owner })).member;
  const people = { outsider, nameless };
  for (const role of roles) people[role] = await bearer(`user-${role}`, { displayName: `表示 ${role}`, role: 'owner' });
  for (const [label, headers] of [['no token', {}], ...Object.entries(people)]) {
    const inside = roles.includes(label);
    const write = label === 'no token' ? 401 : 403;
    const seen = label === 'no token' ? 401 : inside ? 200 : 403;
    await get(`${label} reads`, T, seen, undefined, { headers });
    await get(`${label} reads members`, `${T}/members`, seen, undefined, { headers });
    await patch(`${label} updates`, T, write, { name: 'hijack' }, { headers });
    await patch(`${label} updates, bad body`, T, write, undefined, { raw: '{', headers });
    await del(`${label} deletes`, T, write, undefined, { headers });
    await post(`${label} adds`, `${T}/members`, write, { user_id: 'friend', role: 'owner' }, { headers });
    await patch(`${label} promotes`, `${T}/members/${member.viewer.id}`, write, { role: 'owner' }, { headers });
    await patch(`${label} changes missing`, `${T}/members/missing`, write, { role: 'owner' }, { headers });
    await del(`${label} removes`, `${T}/members/${member.viewer.id}`, write, undefined, { headers });
  }

  // owner どうし。別の project の owner は手を出せない
  await patch('owner of another project updates', T, 403, { name: 'x' }, { headers: nameless });
  await patch('owner reaches a member of another project', `${base}/${quiet.id}/members/${member.viewer.id}`, 404, { role: 'owner' }, { headers: nameless });
  await del('owner removes a member of another project', `${base}/${quiet.id}/members/${member.viewer.id}`, 404, undefined, { headers: nameless });
  await patch('update without a display name', `${base}/${quiet.id}`, 200, { name: 'Quiet 2' }, { headers: nameless });
  await patch('promote the planner', `${T}/members/${member.planner.id}`, 200, { role: 'owner' }, { headers: owner });
  await patch('new owner updates', T, 200, { description: '新しい owner' }, { headers: people.planner });
  const first = read(await get('members', `${T}/members`, 200, undefined, { headers: people.planner })).items.find((m) => m.userId === 'user-owner');
  await del('new owner removes the first owner', `${T}/members/${first.id}`, 200, undefined, { headers: people.planner });
  await patch('removed owner updates', T, 403, { name: 'x' }, { headers: owner });
  await get('removed owner lists', base, 200, undefined, { headers: owner });
  await del('new owner deletes', T, 200, undefined, { headers: people.planner });
  await get('viewer reads the deleted project', T, 200, undefined, { headers: people.viewer });
  await dumpAll(kit);

  // 同時に来た要求で利用者が混ざらない (C++ は要求の利用者をスレッドごとに持つ)
  const crowd = [];
  for (let i = 0; i < 60; i += 1) crowd.push(`crowd-${i % 6}`);
  const tokens = new Map();
  for (const user of new Set(crowd)) tokens.set(user, await bearer(user, { displayName: `表示 ${user}` }));
  await Promise.all(crowd.map(async (user) => {
    const headers = { 'content-type': 'application/json', ...tokens.get(user) };
    const res = await sendTo(kit.targetPort, 'POST', base, headers, JSON.stringify({ name: user, org_id: 'crowd' }));
    assert.equal(res.status, 201, res.body);
    const { project } = JSON.parse(res.body);
    assert.equal(project.ownerUserId, user);
    const me = await sendTo(kit.targetPort, 'GET', `${base}/${project.id}/members`, headers);
    assert.deepEqual(JSON.parse(me.body).items.map((m) => [m.userId, m.displayName, m.role]), [[user, `表示 ${user}`, 'owner']]);
  }));
  await kit.dump('crowd', `SELECT p.name, p.owner_user_id, m.user_id, m.display_name, a.actor_user_id, a.actor_display_name, count(*)::int AS rows
    FROM projects p JOIN project_members m ON m.project_id = p.id JOIN audit_log a ON a.project_id = p.id WHERE p.org_id = 'crowd'
    GROUP BY 1, 2, 3, 4, 5, 6 ORDER BY 1, 2, 3, 4, 5, 6`);
}

export default [
  { name: '01-projects-local', run: localProjects },
  { name: '01-projects-multi-user', multiUser: true, run: multiUserProjects },
];
