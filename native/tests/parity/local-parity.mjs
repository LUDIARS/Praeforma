#!/usr/bin/env node
// 個人用モードで Node 版 (server/src/local.ts) と praeforma-native を同じ SQLite・同じ web/dist で立て、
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
import { createRequire } from 'node:module';
import { execFileSync, spawn } from 'node:child_process';
import { chmodSync, chownSync, existsSync, mkdirSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { request } from 'node:http';
import { createServer } from 'node:net';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';

const repoRoot = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..', '..');
const { values } = parseArgs({ options: { native: { type: 'string' }, 'pg-bindir': { type: 'string' } } });
if (!values.native) {
  console.error('usage: local-parity.mjs --native <path to praeforma-native> [--pg-bindir <PostgreSQL bin dir>]');
  process.exit(2);
}
const serverRequire = createRequire(join(repoRoot, 'server', 'package.json'));

const PUBLIC_URL = 'https://pf.example.test';
const VIEWER = 'https://viewer.example.test';
const COMPARED_HEADERS = ['content-type', 'cache-control', 'cdn-cache-control', 'cloudflare-cdn-cache-control',
  'pragma', 'expires', 'access-control-allow-origin', 'vary'];

function freePort() {
  return new Promise((ok, ng) => {
    const s = createServer();
    s.once('error', ng);
    s.listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => ok(port)); });
  });
}

// fetch は URL の ".." を潰すので、生のパスを送れる node:http を使う。
function send(port, method, path, headers, body) {
  return new Promise((ok, ng) => {
    const req = request({ host: '127.0.0.1', port, method, path, headers }, (res) => {
      const chunks = [];
      res.on('data', (c) => chunks.push(c));
      res.on('end', () => ok({ status: res.statusCode, headers: res.headers, body: Buffer.concat(chunks).toString('utf8') }));
    });
    req.on('error', ng);
    req.setTimeout(10_000, () => req.destroy(new Error(`timeout ${method} ${path}`)));
    req.end(body);
  });
}

async function waitHealthy(port, child, name) {
  const until = Date.now() + 60_000;
  while (Date.now() < until) {
    if (child.exitCode !== null) throw new Error(`${name} exited early (${child.exitCode})`);
    try {
      const res = await send(port, 'GET', '/api/health', {});
      if (res.status === 200) return;
    } catch { /* まだ待ち受けていない */ }
    await new Promise((r) => setTimeout(r, 250));
  }
  throw new Error(`${name} did not become healthy`);
}

function start(name, command, args, env) {
  const child = spawn(command, args, { cwd: repoRoot, env: { ...process.env, ...env }, stdio: ['ignore', 'pipe', 'pipe'] });
  let log = '';
  child.stdout.on('data', (d) => { log += d; });
  child.stderr.on('data', (d) => { log += d; });
  child.log = () => log;
  child.label = name;
  return child;
}

// 使い捨ての Postgres クラスタ (trust 認証・127.0.0.1 だけ)。資格情報は持たない。
// root では initdb が動かないので postgres ユーザで動かす。
function pgBindir() {
  if (values['pg-bindir']) return values['pg-bindir'];
  const base = '/usr/lib/postgresql';
  if (existsSync(base)) {
    const versions = readdirSync(base).filter((v) => existsSync(join(base, v, 'bin', 'initdb'))).sort((a, b) => Number(b) - Number(a));
    if (versions.length) return join(base, versions[0], 'bin');
  }
  return dirname(execFileSync('which', ['initdb']).toString().trim());
}
const asRoot = process.getuid?.() === 0;
function pgRun(bin, args) {
  const cmd = join(pgBindir(), bin);
  return asRoot ? execFileSync('runuser', ['-u', 'postgres', '--', cmd, ...args], { stdio: 'pipe' })
    : execFileSync(cmd, args, { stdio: 'pipe' });
}
async function startPostgres(dir) {
  const data = join(dir, 'data');
  mkdirSync(dir, { recursive: true });
  if (asRoot) {
    const uid = Number(execFileSync('id', ['-u', 'postgres']).toString());
    const gid = Number(execFileSync('id', ['-g', 'postgres']).toString());
    chmodSync(dirname(dir), 0o711); // mkdtemp は 0700 なので postgres ユーザが中へ入れない
    chownSync(dir, uid, gid);
  }
  pgRun('initdb', ['-D', data, '-U', 'pf', '--auth=trust', '-E', 'UTF8', '--locale=C.UTF-8']);
  const port = await freePort();
  pgRun('pg_ctl', ['-D', data, '-l', join(dir, 'postgres.log'), '-w', 'start',
    '-o', `-p ${port} -k ${dir} -c listen_addresses=127.0.0.1 -c fsync=off`]);
  const { Client } = serverRequire('pg');
  const admin = new Client({ connectionString: `postgres://pf@127.0.0.1:${port}/postgres` });
  await admin.connect();
  await admin.query('CREATE DATABASE praeforma');
  await admin.end();
  return { url: `postgres://pf@127.0.0.1:${port}/praeforma`, stop: () => pgRun('pg_ctl', ['-D', data, '-m', 'fast', '-w', 'stop']) };
}

const work = mkdtempSync(join(tmpdir(), 'pf-parity-'));
const children = [];
let failures = 0;
let pgServer = null;
try {
  pgServer = await startPostgres(join(work, 'pg'));
  // npm run migrate -w server と同じ (server/ で migrations/ を読む)
  execFileSync(process.execPath, ['--import', 'tsx', 'scripts/migrate.ts'],
    { cwd: join(repoRoot, 'server'), env: { ...process.env, PRAEFORMA_DATABASE_URL: pgServer.url }, stdio: 'pipe' });
  const [nodePort, nativePort] = [await freePort(), await freePort()];
  // プロジェクト一覧は git の更新順に並ぶ。名前 (大文字小文字を問わない) か anatomiaRepo と同じディレクトリの reflog を読む
  const repos = join(work, 'repos');
  const reflog = (ts, msg) => `${'0'.repeat(40)} ${'1'.repeat(40)} A <a@example.invalid> ${ts} +0900\t${msg}\n`;
  const fakeRepo = (name, log) => {
    mkdirSync(join(repos, name, '.git', 'logs'), { recursive: true });
    if (log !== null) writeFileSync(join(repos, name, '.git', 'logs', 'HEAD'), log);
  };
  fakeRepo('OTHER', reflog(1790000000, 'commit: a') + reflog(1790000500, 'checkout: moving'));
  fakeRepo('linked-repo', reflog(1790000900, 'commit: b'));
  fakeRepo('ﾌﾟﾛｼﾞｪｸﾄ', null);
  mkdirSync(join(repos, 'plain-dir'), { recursive: true });
  mkdirSync(join(repos, 'Gitfile'), { recursive: true });
  writeFileSync(join(repos, 'Gitfile', '.git'), 'gitdir: ../linked-repo/.git\n');
  const common = {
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
  await post('POST', `${P}/specs`, { code: 'S-2', title: 'two', targets: [{ kind: 'domain', ref_id: child.id }] });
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

  const apiPaths = [
    '/api/auth/me', P, `${P}/members`, `/api/projects/${other.id}`, '/api/projects/missing',
    `${P}/domains`, `${P}/domains/${root.id}`, `${P}/domains/${child.id}`, `${P}/domains/missing`, `/api/projects/${other.id}/domains`,
    `${P}/objects`, `${P}/objects?limit=1`, `${P}/objects?limit=1&offset=1`, `${P}/objects?domain=${root.id}`,
    `${P}/objects?limit=0`, `${P}/objects?limit=abc`, `${P}/objects?offset=-1`, `${P}/objects?limit=500`, `${P}/objects?limit=1.5`,
    `${P}/objects?limit=0x2`, `${P}/objects?limit=%201%20`, `${P}/objects?limit=1&limit=2`, `${P}/objects?domain=`,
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
  // native に直接送ったときだけ違ってよいもの (理由つき)。fwd は必ず一致させる。
  // 同じキーのクエリ: Hono は最初の値、Portus は最後の値を読む。移行中は Node 版が最初の値だけにそろえて転送する。
  // C++ が 8889 を受ける段6までに、Portus で生のクエリを読めるようにする。
  const nativeDirectKnown = new Set([`${P}/objects?limit=1&limit=2`]);
  let apiFailures = 0;
  for (const path of apiPaths) {
    const [a, b, c] = await Promise.all([send(nodePort, 'GET', path, {}), send(nativePort, 'GET', path, {}), send(fwdPort, 'GET', path, {})]);
    const diffs = [];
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
  for (const c of children) c.kill('SIGTERM');
  await new Promise((r) => setTimeout(r, 300));
  try { pgServer?.stop(); } catch (e) { console.error(`pg_ctl stop failed: ${e}`); }
  rmSync(work, { recursive: true, force: true });
}
process.exit(failures === 0 ? 0 : 1);
