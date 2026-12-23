// SDK と同梱クライアントが送る要求を、C++ に直接つないだときも同じ応答にする (段6 で C++ が 8889 を受ける形の確認)。
//   libraries/browser-live-review・Ergo の ergo_live_review: POST /revision-tasks (別 origin の preflight、Authorization、再送、画像)
//   libraries/browser-overlay・native-overlay: GET /review-overlay (format=tela)
//   Packages/jp.ludiars.praeforma (Unity): projects・specs・layouts・review-overlay・spec-fragments
// Unity が使う references・feedback は 09-*、unity-scene-specs は 07-* の suite で確かめる。
import assert from 'node:assert/strict';
import { postSubmission } from '../../../../libraries/browser-live-review/transport.mjs';
import { PUBLIC_URL } from '../kit.mjs';

const VIEWER = 'https://viewer.example.test';
const PNG = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 1]).toString('base64');
const SUBMISSION = '0b6f2a1e-4c3d-4e5f-8a9b-0c1d2e3f4a5b';

function submission(layoutId, id = SUBMISSION, extra = {}) {
  return JSON.stringify({
    schema: 'pf-live-review/1', clientSubmissionId: id, createdAt: '2026-12-22T05:00:00.000Z',
    app: { name: 'SDK', build: '1.0.0', platform: 'web', engine: 'web' },
    shots: [{ id: 's1', scene: { layoutId, name: 'Main' }, viewport: { width: 200, height: 400, scale: 2 }, frame: 7, paused: true,
      image: { contentType: 'image/png', dataBase64: PNG } }],
    annotations: [{ id: 'a1', shotId: 's1', kind: 'select', note: 'HP バーを左上へ', rect: [120, 80, 2400, 300],
      target: { kind: 'dom', id: 'hp', label: 'HP', attrs: {} } }],
    ...extra,
  });
}

async function clients(kit, { auth = {}, otherAuth = null, origins }) {
  const project = (await kit.seed('POST', '/api/projects', { name: 'SDK', org_id: 'org' })).project;
  const P = `/api/projects/${project.id}`;
  const domain = (await kit.seed('POST', `${P}/domains`, { name: 'Core' })).domain;
  const layout = (await kit.seed('POST', `${P}/layouts`, { name: 'Main' })).layout;
  await kit.seed('POST', `${P}/specs`, { code: 'S-1', title: 'HP', targets: [{ kind: 'domain', ref_id: domain.id }, { kind: 'layout', ref_id: layout.id }] });
  const get = (label, path, status = 200, headers = {}) => kit.request(label, { method: 'GET', path, status, headers: { ...auth, ...headers } });

  // 別 origin のページからの preflight と、読めないとき (許可外) の扱い
  for (const [name, { origin, preflight, get: getStatus }] of Object.entries(origins)) {
    const headers = { origin, 'access-control-request-method': 'POST', 'access-control-request-headers': 'authorization,content-type' };
    await kit.request(`preflight ${name}`, { method: 'OPTIONS', path: `${P}/revision-tasks`, status: preflight, headers });
    await kit.request(`preflight unknown path ${name}`, { method: 'OPTIONS', path: '/api/nowhere', status: preflight, headers });
    await get(`overlay from ${name}`, `${P}/review-overlay?layout_id=${layout.id}`, getStatus, { origin });
  }

  // ライブレビュー: SDK の送信の関数をそのまま使う
  const sdk = async (label, bytes, headers = auth) => {
    const result = await postSubmission({ url: `http://127.0.0.1:${kit.targetPort}${P}/revision-tasks`, bytes, headers: () => ({ origin: PUBLIC_URL, ...headers }) });
    kit.record(`sdk ${label}`, result);
    return result;
  };
  const bytes = new TextEncoder().encode(submission(layout.id));
  const first = await sdk('submit', bytes);
  assert.equal(first.outcome, 'done', JSON.stringify(first));
  const again = await sdk('resend the same bytes', bytes);
  assert.equal(again.replayed, true);
  assert.equal((await sdk('resend other bytes', new TextEncoder().encode(`${submission(layout.id)} `))).status, 409);
  assert.equal((await sdk('invalid', new TextEncoder().encode('{'))).status, 400);
  if (otherAuth) {
    assert.equal((await sdk('without a token', bytes, {})).outcome, 'config');
    assert.equal((await sdk('not a member', bytes, otherAuth)).outcome, 'config');
  }
  await kit.request('submit without origin', { method: 'POST', path: `${P}/revision-tasks`, raw: submission(layout.id, '0b6f2a1e-4c3d-4e5f-8a9b-0c1d2e3f4a5c'),
    status: kit.multiUser ? 201 : 403, headers: { ...auth, origin: undefined } });
  await kit.request('submitted image', { method: 'GET', path: `${P}/revision-tasks/${first.task.id}/images/s1`, status: 200, headers: auth, bytes: true });
  await get('submitted task', `${P}/revision-tasks/${first.task.id}`);

  // オーバーレイと Unity エディタ
  await get('overlay', `${P}/review-overlay`);
  await get('overlay tela', `${P}/review-overlay?format=tela&layout_id=${layout.id}`);
  await get('projects', '/api/projects');
  await get('specs page', `${P}/specs?limit=50&offset=0`);
  await get('layouts', `${P}/layouts`);
  await kit.request('spec fragment (charset)', { method: 'POST', path: `${P}/spec-fragments`, status: 201,
    headers: { ...auth, 'content-type': 'application/json; charset=utf-8' },
    body: { content: 'Unity から', sourceEventId: '00000000-0000-4000-8000-000000000001' } });

  // 表に無いパス・メソッドと HEAD
  await kit.request('head', { method: 'HEAD', path: `${P}/layouts`, status: 200, headers: auth });
  await kit.request('unknown under a project', { method: 'GET', path: `${P}/nowhere/deep`, status: kit.multiUser ? 404 : 200, headers: auth });
  await kit.request('unknown write', { method: 'POST', path: `${P}/nowhere`, status: 404, headers: auth, body: {} });
  await kit.request('trailing slash write', { method: 'POST', path: `${P}/layouts/`, status: 404, headers: auth, body: { name: 'x' } });
  if (kit.multiUser) {
    await kit.request('unknown without a token', { method: 'GET', path: `${P}/nowhere`, status: 404 });
    await kit.request('unknown outside projects', { method: 'GET', path: '/api/nowhere', status: 404 });
    await kit.request('root', { method: 'GET', path: '/', status: 404 });
  }
}

export default [
  {
    name: '00-sdk-local',
    setup: () => ({ env: { PRAEFORMA_ALLOWED_ORIGINS: VIEWER } }),
    run: (kit) => clients(kit, { origins: {
      self: { origin: PUBLIC_URL, preflight: 204, get: 200 },
      viewer: { origin: VIEWER, preflight: 204, get: 200 },
      other: { origin: 'https://evil.example.test', preflight: 403, get: 403 },
    } }),
  },
  {
    name: '00-sdk-multi-user',
    multiUser: true,
    async run(kit) {
      const bearer = async (...args) => ({ authorization: `Bearer ${await kit.cernere.token(...args)}` });
      const owner = await bearer('user-owner', { displayName: 'オーナー', projectKey: 'praeforma' });
      const outsider = await bearer('user-outsider');
      const me = (label, headers, status) => kit.request(`me ${label}`, { method: 'GET', path: '/api/auth/me', status, headers });
      await me('owner', owner, 200);
      await me('no display name', outsider, 200);
      await me('no token', {}, 401);
      await me('basic', { authorization: 'Basic eDp5' }, 401);
      await me('garbage', { authorization: 'Bearer v4.public.AAAA' }, 401);
      await me('other audience', await bearer('u', {}, { audience: 'https://other.example.test' }), 401);
      await me('expired', await bearer('u', { exp: '2020-01-01T00:00:00.000Z' }, { expiresIn: undefined }), 401);
      await me('service token', await bearer('u', { kind: 'service' }), 401);
      await me('unknown key', { authorization: `Bearer ${await kit.cernere.foreignToken('u')}` }, 401);
      kit.seedHeaders = owner;
      await clients(kit, { auth: owner, otherAuth: outsider, origins: { anywhere: { origin: 'https://anywhere.example.test', preflight: 204, get: 200 } } });
      await kit.dump('audit', 'SELECT * FROM audit_log ORDER BY id');
      await kit.dump('tasks', "SELECT source_event_id, status, title, revision FROM spec_revision_tasks ORDER BY created_at, source_event_id");
    },
  },
];
