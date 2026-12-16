#!/usr/bin/env node
// 個人用モードで Node 版 (server/src/local.ts) と praeforma-native を同じ Postgres・同じ web/dist で立て、
// native が受け持つ要求 (GET /api/health・web/dist の配信・段1の読み取り API) の応答を突き合わせる。
// 読み取り API は Node 版の API でデータを入れてから、次の 3 つを比べる:
//   node   = Node 版だけ (転送なし)
//   native = praeforma-native に直接
//   fwd    = PRAEFORMA_NATIVE_URL で native へ転送する Node 版 (移行中の実際の構成)
//
//   node native/tests/parity/local-parity.mjs --native <praeforma-native の実行ファイル>
//
// 先に `npm ci` と `npm run build:web` が要る。Node 版が DB を作り、native はそれを開く。
// 比べるもの: ステータス、本文 (health は port を除く)、Content-Type・キャッシュ無効化・CORS のヘッダ。
import { createServer } from 'node:http';
import { mkdirSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { freePort, migrate, repoRoot, send, serverRequire, start, startPostgres, waitHealthy } from './lib.mjs';

const { values } = parseArgs({ options: { native: { type: 'string' }, 'pg-bindir': { type: 'string' } } });
if (!values.native) {
  console.error('usage: local-parity.mjs --native <path to praeforma-native> [--pg-bindir <PostgreSQL bin dir>]');
  process.exit(2);
}

const PUBLIC_URL = 'https://pf.example.test';
const VIEWER = 'https://viewer.example.test';
const COMPARED_HEADERS = ['content-type', 'cache-control', 'cdn-cache-control', 'cloudflare-cdn-cache-control',
  'pragma', 'expires', 'access-control-allow-origin', 'vary'];

const work = mkdtempSync(join(tmpdir(), 'pf-parity-'));
const children = [];
let failures = 0;
let pgServer = null;
// 自分で立てたループバックの応答だけを使い、実際の Actio には接続しない。
let expectedPath, reviewSpec;
const actio = createServer((req, res) => {
  if (req.url !== expectedPath || req.headers['x-api-client-id'] !== 'fixture' ||
      req.headers['x-api-client-secret'] !== 'fixture' || req.headers['x-decided-by'] !== 'local-reviewer') {
    res.writeHead(403).end();
    return;
  }
  const item = { kind: 'spec', id: reviewSpec.id, title: reviewSpec.title, specificationRevision: 'r',
    state: 'completed', tasks: [{ id: 't', title: 'Fix', status: 'done', isBacklog: false }], confirmation: null };
  res.setHeader('content-type', 'application/json');
  res.end(JSON.stringify({ projectId: req.url.split('/').at(-3), items: [item, { ...item, id: 'absent' }] }));
});
try {
  pgServer = await startPostgres(join(work, 'pg'), values['pg-bindir']);
  migrate(pgServer.url);
  const [nodePort, nativePort] = [await freePort(), await freePort()];
  // プロジェクト一覧は git の更新順に並ぶ。名前 (大文字小文字を問わない) か anatomiaRepo と同じディレクトリの reflog を読む
  const repos = join(work, '試験 repos');
  const reflog = (ts, msg) => `${'0'.repeat(40)} ${'1'.repeat(40)} A <a@example.invalid> ${ts} +0900\t${msg}\n`;
  const fakeRepo = (name, log) => {
    mkdirSync(join(repos, name, '.git', 'logs'), { recursive: true });
    if (log !== null) writeFileSync(join(repos, name, '.git', 'logs', 'HEAD'), log);
  };
  fakeRepo('OTHER', reflog(1790000000, 'commit: a') + reflog(1790000500, 'checkout: moving'));
  fakeRepo('linked-repo', reflog(1790000900, 'commit: b'));
  fakeRepo('日本語 worktree', reflog(1790000900, 'commit: c'));
  fakeRepo('ﾌﾟﾛｼﾞｪｸﾄ', null);
  mkdirSync(join(repos, 'plain-dir'), { recursive: true });
  mkdirSync(join(repos, 'Gitfile'), { recursive: true });
  writeFileSync(join(repos, 'Gitfile', '.git'), 'gitdir: ../日本語 worktree/.git\n');
  await new Promise(resolve => actio.listen(0, '127.0.0.1', resolve));
  const common = {
    PRAEFORMA_ACTIO_URL: `http://127.0.0.1:${actio.address().port}`,
    PRAEFORMA_ACTIO_CLIENT_ID: 'fixture', PRAEFORMA_ACTIO_CLIENT_SECRET: 'fixture',
    PRAEFORMA_LOCAL_MODE: '1',
    PRAEFORMA_LOCAL_STORAGE: 'postgres',
    PRAEFORMA_DATABASE_URL: pgServer.url,
    PRAEFORMA_PUBLIC_URL: PUBLIC_URL,
    PRAEFORMA_ALLOWED_ORIGINS: VIEWER,
    EXCUBITOR_SERVICE_VERSION: '',
    PRAEFORMA_SERVICE_VERSION: '',
    npm_package_version: '',
    PRAEFORMA_GIT_REPOS_ROOT: repos,
  };
  const node = start('node', process.execPath, ['--import', 'tsx', 'server/src/local.ts'], { ...common, PRAEFORMA_PORT: String(nodePort) });
  children.push(node);
  await waitHealthy(nodePort, node, 'node');
  const native = start('native', resolve(values.native), [], { ...common, PRAEFORMA_PORT: String(nativePort), PRAEFORMA_REPO_ROOT: repoRoot });
  children.push(native);
  await waitHealthy(nativePort, native, 'native');

  const asset = readdirSync(join(repoRoot, 'web', 'dist', 'assets')).find((f) => f.endsWith('.js'));
  const origins = {
    none: () => ({}),
    self: (port) => ({ origin: `http://127.0.0.1:${port}` }),
    localhost: (port) => ({ origin: `http://localhost:${port}` }),
    public: () => ({ origin: PUBLIC_URL }),
    viewer: () => ({ origin: VIEWER }),
    evil: () => ({ origin: 'https://evil.example.test' }),
    trailing: (port) => ({ origin: `http://127.0.0.1:${port}/` }),
    nullOrigin: () => ({ origin: 'null' }),
  };
  const paths = ['/api/health', '/', '/index.html', `/assets/${asset}`, '/projects/abc/specs', '/projects/abc/',
    '/assets', '/missing.png', '/api/not-ported-yet', '/assets/../../server/package.json', '/%2e%2e/server/package.json'];
  const cases = [];
  for (const path of paths) cases.push({ path, origin: 'none' });
  for (const origin of Object.keys(origins)) cases.push({ path: '/api/health', origin }, { path: '/', origin });

  for (const c of cases) {
    const [a, b] = await Promise.all([
      send(nodePort, 'GET', c.path, origins[c.origin](nodePort)),
      send(nativePort, 'GET', c.path, origins[c.origin](nativePort)),
    ]);
    const diffs = [];
    if (a.status !== b.status) diffs.push(`status ${a.status} != ${b.status}`);
    let bodyA = a.body; let bodyB = b.body;
    if (c.path === '/api/health' && a.status === 200 && b.status === 200) {
      const strip = (t) => { const j = JSON.parse(t); delete j.port; return JSON.stringify(j); };
      bodyA = strip(bodyA); bodyB = strip(bodyB);
    }
    if (c.path.startsWith('/assets/') && !a.bytes.equals(b.bytes)) diffs.push('asset bytes differ');
    if (bodyA !== bodyB) diffs.push(`body differs (${bodyA.length} vs ${bodyB.length} bytes): ${bodyA.slice(0, 120)} | ${bodyB.slice(0, 120)}`);
    for (const h of COMPARED_HEADERS) {
      const va = a.headers[h] ?? null;
      let vb = b.headers[h] ?? null;
      // ACAO は自分自身の Origin を返すので、ポートだけを置き換えて比べる
      if (h === 'access-control-allow-origin' && typeof vb === 'string') vb = vb.replace(`:${nativePort}`, `:${nodePort}`);
      if (va !== vb) diffs.push(`header ${h}: ${JSON.stringify(va)} != ${JSON.stringify(vb)}`);
    }
    const label = `GET ${c.path} origin=${c.origin}`;
    if (diffs.length) {
      failures += 1;
      console.log(`FAIL ${label}\n  ${diffs.join('\n  ')}`);
    } else {
      console.log(`ok   ${label} (${a.status})`);
    }
  }
  console.log(`${cases.length - failures}/${cases.length} matched (health / web)`);

  // ── 段1: 読み取り API ──
  const fwdPort = await freePort();
  const fwd = start('fwd', process.execPath, ['--import', 'tsx', 'server/src/local.ts'],
    { ...common, PRAEFORMA_PORT: String(fwdPort), PRAEFORMA_NATIVE_URL: `http://127.0.0.1:${nativePort}` });
  children.push(fwd);
  await waitHealthy(fwdPort, fwd, 'fwd');

  const post = async (method, path, payload, expect = [200, 201]) => {
    const res = await send(nodePort, method, path, { origin: `http://127.0.0.1:${nodePort}`, 'content-type': 'application/json' },
      JSON.stringify(payload));
    if (!expect.includes(res.status)) throw new Error(`seed ${method} ${path} -> ${res.status} ${res.body}`);
    return JSON.parse(res.body);
  };
  const project = (await post('POST', '/api/projects', { name: 'Parity 日本語', org_id: 'org-a', platforms: ['web', 'unity'] })).project;
  const other = (await post('POST', '/api/projects', { name: 'Other', org_id: 'org-b' })).project;
  const P = `/api/projects/${project.id}`;
  // 一覧の検索 (NFKC + 小文字)・チーム・並び (git の更新順 → 更新時刻 → id) を試すプロジェクト
  const kana = (await post('POST', '/api/projects', { name: 'ﾌﾟﾛｼﾞｪｸﾄ', org_id: 'org-b', description: 'ＦＵＬＬ　ｗｉｄｔｈ ① ﬁle' })).project;
  const linked = (await post('POST', '/api/projects', { name: 'Linked', org_id: 'Org-C' })).project;
  const gitfile = (await post('POST', '/api/projects', { name: 'gitfile', org_id: 'org-a' })).project;
  const tieA = (await post('POST', '/api/projects', { name: 'Tie A', org_id: 'org-z' })).project;
  const tieB = (await post('POST', '/api/projects', { name: 'Tie B', org_id: 'org-z' })).project;
  const gone = (await post('POST', '/api/projects', { name: 'Gone', org_id: 'org-gone' })).project;
  const root = (await post('POST', `${P}/domains`, { name: 'B root', color: '#112233',
    required_attrs: [{ name: 'hp', type: 'number', default: 10 }, { name: 'tag', type: 'string' }] })).domain;
  const child = (await post('POST', `${P}/domains`, { name: 'A child', parent_id: root.id,
    required_attrs: [{ name: 'hp', type: 'number', default: 0.1 }, { name: 'mp', type: 'number', default: 1e21 }] })).domain;
  const obj1 = (await post('POST', `${P}/objects`, { domain_id: child.id, label: 'ラベル', description: ' 説明 ' })).object;
  const obj2 = (await post('POST', `${P}/objects`, { domain_id: root.id, label: 'b-object' })).object;
  await post('PUT', `${P}/objects/${obj1.id}/attrs`, { attrs: [
    { key: 'k', value: { a: 0.1, b: 1e21, c: '\u2028\u00e9"q"', d: [1.5, -0, 123456789012], e: null } },
    { key: 'flag', value: true }] });
  const lay1 = (await post('POST', `${P}/layouts`, { name: 'Main', is_default: true })).layout;
  const lay2 = (await post('POST', `${P}/layouts`, { name: 'Alpha', kind: 'ui-2d' })).layout;
  const tr = (await post('POST', `${P}/transitions`, { from_layout_id: lay1.id, to_layout_id: lay2.id, label: 'go', ordinal: 1 })).transition;
  await post('POST', `${P}/transitions`, { from_layout_id: lay2.id, to_layout_id: lay1.id, ordinal: 0 });
  // 配置とカメラ (real の値・transform の配列)。別 project の layout と削除済みの layout も引く
  await post('PUT', `${P}/layouts/${lay1.id}/objects`, { items: [
    { object_id: obj1.id, position: [1.5, -0, 1e21], rotation: [0, 0, 0, 1], scale: [1, 1, 1], ordinal: 2, lock_transform: true },
    { object_id: obj2.id, position: [0.1, 0.2, 0.3], ordinal: 0 },
  ] });
  await post('POST', `${P}/layouts/${lay1.id}/cameras`, { name: 'Side', kind: 'orthographic', ortho_size: 0.1, near: 0.3, far: 1e6 }, [200, 201]);
  await post('POST', `${P}/layouts/${lay1.id}/cameras`, { name: 'Front', fov: 33.333333, position: [0, 1.6, -5], target: [0, 0, 0], up: [0, 1, 0], is_default: true }, [200, 201]);
  const otherLay = (await post('POST', `/api/projects/${other.id}/layouts`, { name: 'Elsewhere' })).layout;
  const goneLay = (await post('POST', `${P}/layouts`, { name: 'Gone layout' })).layout;
  await post('DELETE', `${P}/layouts/${goneLay.id}`, undefined, [200, 204]);
  await post('POST', `${P}/specs`, { code: 'S-1', title: '一つ目', status: 'review', preconditions: ['前提'], targets: [{ kind: 'domain', ref_id: root.id }] });
  await post('POST', `${P}/specs`, { code: 'S-2', title: 'two', targets: [{ kind: 'domain', ref_id: child.id }, { kind: 'object', ref_id: obj1.id }] });
  const m = (o) => ({ id: 'm1', subject: '', metric: 'Latency', unit: 'ms', method: '', period: '', target: '', observed: null, ...o });
  const c = (o) => ({ id: 'c1', subject: '', condition: '', judgement: '', reward: { content: '', amount: null, unit: null },
    grantTiming: '', exceptions: '', ...o });
  const termsSpec = (await post('POST', `${P}/specs`, { code: 'S-3', title: 'terms', targets: [{ kind: 'domain', ref_id: root.id }],
    measurements: [m({ observed: { value: 0.1, unit: 's', observedAt: null, ref: 'log' } }), m({ id: 'm2', metric: 'LATENCY', period: '7日', target: 'p95' }),
      m({ id: 'm3', subject: 'Σ', metric: 'ΑΣ', target: 'x' }), m({ id: 'm4', subject: 'Σ', metric: 'ας', unit: 's', target: 'x' })],
    contracts: [c({ reward: { content: 'コイン', amount: 1e21, unit: null } }), c({ id: 'c2', subject: '勝利', condition: 'a', judgement: 'b',
      reward: { content: 'x', amount: null, unit: null }, grantTiming: 'c' })],
    acceptance: [{ text: '二番目', ordinal: 2, level: 'assertion', expression: 'a == 1' }, { text: '一番目', ordinal: 1, kind: 'negative', enabled: false }],
  })).spec;
  // POST は検査して整えた値しか入れないので、保存値の壊れ方は DB に直接書いて試す
  const rawSpec = (await post('POST', `${P}/specs`, { code: 'S-4', title: 'raw', targets: [{ kind: 'domain', ref_id: root.id }] })).spec;
  const badSpec = (await post('POST', `${P}/specs`, { code: 'S-5', title: 'bad', targets: [{ kind: 'domain', ref_id: root.id }] })).spec;
  // contracts は JSON 文字列を jsonb の文字列として入れる (Drizzle はもう一度 JSON.parse する)
  const { Client } = serverRequire('pg');
  const raw = new Client({ connectionString: pgServer.url });
  await raw.connect();
  await raw.query('UPDATE specs SET measurements = $1::jsonb, contracts = $2::jsonb WHERE id = $3',
    [JSON.stringify([m({ id: ' m1 ', metric: ' Latency ', unit: ' ms ', target: '  ' })]), JSON.stringify(JSON.stringify([c({ subject: ' 名前 ' })])), rawSpec.id]);
  await raw.query('UPDATE specs SET measurements = $1::jsonb WHERE id = $2', [JSON.stringify([m({ extra: true })]), badSpec.id]);
  // 時刻の端 (マイクロ秒の切り捨て・V8 の年の解釈) と real・bigserial の値
  await raw.query("UPDATE objects SET created_at = '2026-12-14 09:00:00.123999+00', updated_at = '0099-06-01 00:00:00+00' WHERE id = $1", [obj1.id]);
  await raw.query("UPDATE object_attrs SET updated_at = '1969-12-31 23:59:59.9995+00' WHERE object_id = $1", [obj1.id]);
  await raw.query('UPDATE projects SET anatomia_repo = $1 WHERE id = $2', ['Linked-Repo', linked.id]);
  await raw.query("UPDATE projects SET updated_at = '2000-01-01 00:00:00.5+00' WHERE id = ANY($1)", [[tieA.id, tieB.id, kana.id]]);
  await raw.query("UPDATE projects SET deleted_at = now() WHERE id = $1", [gone.id]);
  await raw.end();

  reviewSpec = termsSpec;
  expectedPath = `/api/teams/org-a/planning/praeforma/projects/${project.id}/implementation/service`;
  const apiPaths = [
    `${P}/review-overlay`, `${P}/review-overlay?format=tela`, `${P}/review-overlay/manifest`,
    `${P}/layouts/${lay1.id}/scene-editor`, `${P}/layouts/${lay1.id}/scene-editor/required-parts`,
    '/api/auth/me', P, `${P}/members`, `/api/projects/${other.id}`, '/api/projects/missing',
    `${P}/domains`, `${P}/domains/${root.id}`, `${P}/domains/${child.id}`, `${P}/domains/missing`, `/api/projects/${other.id}/domains`,
    `${P}/objects`, `${P}/objects?limit=1`, `${P}/objects?limit=1&offset=1`, `${P}/objects?domain=${root.id}`,
    `${P}/objects?limit=0`, `${P}/objects?limit=abc`, `${P}/objects?offset=-1`, `${P}/objects?limit=500`, `${P}/objects?limit=1.5`,
    `${P}/objects?limit=0x2`, `${P}/objects?limit=%201%20`, `${P}/objects?limit=1&limit=2`, `${P}/objects?domain=`, `${P}/objects?limit=%31&offset=0+`, `${P}/objects?%6Cimit=1`,
    `${P}/objects/${obj1.id}`, `${P}/objects/missing`,
    `${P}/layouts`, `${P}/layouts/${lay1.id}`, `${P}/layouts/${lay2.id}`, `${P}/layouts/${goneLay.id}`, `${P}/layouts/${otherLay.id}`,
    `/api/projects/${other.id}/layouts/${otherLay.id}`, `${P}/layouts/missing`, `${P}/transitions`, `${P}/transitions?from_layout_id=${lay2.id}`, `${P}/transitions/${tr.id}`, `${P}/transitions/missing`,
    `${P}/specs`, `${P}/specs?status=review`, `${P}/specs?limit=1&offset=1`,
    `${P}/specs/${termsSpec.id}`, `${P}/specs/${rawSpec.id}`, `${P}/specs/${badSpec.id}`, `${P}/specs/missing`,
    `/api/projects/${other.id}/specs/${termsSpec.id}`,
    `${P}/domains/`, `${P}//domains`,
    '/api/projects', '/api/projects?q=parity', '/api/projects?q=%E6%97%A5%E6%9C%AC%E8%AA%9E', '/api/projects?q=%EF%BC%B0%EF%BC%A1%EF%BC%B2',
    '/api/projects?q=%E3%83%97%E3%83%AD%E3%82%B8%E3%82%A7%E3%82%AF%E3%83%88', '/api/projects?q=full%20WIDTH', '/api/projects?q=1%20file',
    '/api/projects?q=%20%20', '/api/projects?q=%E3%80%80tie%E3%80%80b%E3%80%80', '/api/projects?q=org-a', '/api/projects?q=nothing',
    '/api/projects?team=org-b', '/api/projects?team=org-x', '/api/projects?team=Org-C&q=linked', '/api/projects?q=gone',
    '/api/projects?limit=1', '/api/projects?limit=2&offset=1', '/api/projects?offset=100', '/api/projects?limit=1.5&offset=0.5',
    '/api/projects?limit=abc', '/api/projects?offset=-1', '/api/projects?q=', '/api/projects?team=',
  ];
  // 同じキーのクエリも、native は生のクエリを Hono と同じく先勝ちで読むので直接でも一致させる
  const nativeDirectKnown = new Set();
  let apiFailures = 0;
  for (const path of apiPaths) {
    const [a, b, c] = await Promise.all([send(nodePort, 'GET', path, {}), send(nativePort, 'GET', path, {}), send(fwdPort, 'GET', path, {})]);
    const diffs = [];
    if (path.endsWith('/required-parts') && !JSON.parse(a.body).some(item => item.id === obj1.id && item.spec === 'S-2 two')) {
      diffs.push('placed actor missing from required parts');
    }
    if (path === `${P}/review-overlay`) {
      const implementation = JSON.parse(a.body).implementation;
      if (implementation?.state !== 'available' || implementation.items.length !== 1) diffs.push('invalid Actio fixture');
    }
    for (const [name, other] of nativeDirectKnown.has(path) ? [['fwd', c]] : [['native', b], ['fwd', c]]) {
      if (a.status !== other.status) diffs.push(`${name}: status ${a.status} != ${other.status}`);
      if (a.body !== other.body) diffs.push(`${name}: body differs\n    node:   ${a.body.slice(0, 300)}\n    ${name}: ${other.body.slice(0, 300)}`);
      for (const h of ['content-type', 'cache-control', 'vary']) {
        if ((a.headers[h] ?? null) !== (other.headers[h] ?? null)) diffs.push(`${name}: header ${h}: ${a.headers[h]} != ${other.headers[h]}`);
      }
    }
    if (diffs.length) {
      apiFailures += 1;
      console.log(`FAIL GET ${path}\n  ${diffs.join('\n  ')}`);
    } else {
      console.log(`ok   GET ${path} (${a.status})`);
    }
  }
  // 一覧が git の更新順で並んでいること (git の読み取りが黙って外れていても上の一致は通るので、並びそのものも見る)
  const listed = JSON.parse((await send(nodePort, 'GET', '/api/projects', {})).body).items;
  const order = listed.map((p) => `${p.name}:${p.gitUpdatedAt ?? '-'}`).join(' | ');
  const expected = ['gitfile:2026-09-21T14:28:20.000Z', 'Linked:2026-09-21T14:28:20.000Z', 'Other:2026-09-21T14:13:20.000Z',
    'Parity 日本語:-', 'Tie B:-', 'Tie A:-', 'ﾌﾟﾛｼﾞｪｸﾄ:-'].join(' | ');
  if (order !== expected) { apiFailures += 1; console.log(`FAIL project list order\n  got:      ${order}\n  expected: ${expected}`); }
  failures += apiFailures;
  console.log(`${apiPaths.length - apiFailures}/${apiPaths.length} matched (read API)`);
  if (!fwd.log().includes('native forward')) { failures += 1; console.log('FAIL fwd did not enable the native forward'); }
} catch (e) {
  failures += 1;
  console.error(String(e?.stack ?? e));
  for (const c of children) console.error(`--- ${c.label} log ---\n${c.log()}`);
} finally {
  actio.close();
  for (const c of children) c.kill('SIGTERM');
  await new Promise((r) => setTimeout(r, 300));
  try { pgServer?.stop(); } catch (e) { console.error(`pg_ctl stop failed: ${e}`); }
  rmSync(work, { recursive: true, force: true });
}
process.exit(failures === 0 ? 0 : 1);
