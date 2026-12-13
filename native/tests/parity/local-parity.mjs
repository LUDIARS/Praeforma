#!/usr/bin/env node
// 個人用モードで Node 版 (server/src/local.ts) と praeforma-native を同じ SQLite・同じ web/dist で立て、
// native が受け持つ要求 (GET /api/health と web/dist の配信) の応答を突き合わせる。
//
//   node native/tests/parity/local-parity.mjs --native <praeforma-native の実行ファイル>
//
// 先に `npm ci` と `npm run build:web` が要る。Node 版が DB を作り、native はそれを開く。
// 比べるもの: ステータス、本文 (health は port を除く)、Content-Type・キャッシュ無効化・CORS のヘッダ。
import { spawn } from 'node:child_process';
import { mkdtempSync, readdirSync, rmSync } from 'node:fs';
import { request } from 'node:http';
import { createServer } from 'node:net';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';

const repoRoot = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..', '..');
const { values } = parseArgs({ options: { native: { type: 'string' } } });
if (!values.native) {
  console.error('usage: local-parity.mjs --native <path to praeforma-native>');
  process.exit(2);
}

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
function send(port, method, path, headers) {
  return new Promise((ok, ng) => {
    const req = request({ host: '127.0.0.1', port, method, path, headers }, (res) => {
      const chunks = [];
      res.on('data', (c) => chunks.push(c));
      res.on('end', () => ok({ status: res.statusCode, headers: res.headers, body: Buffer.concat(chunks).toString('utf8') }));
    });
    req.on('error', ng);
    req.setTimeout(10_000, () => req.destroy(new Error(`timeout ${method} ${path}`)));
    req.end();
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

const work = mkdtempSync(join(tmpdir(), 'pf-parity-'));
const dbPath = join(work, 'praeforma.sqlite');
const children = [];
let failures = 0;
try {
  const [nodePort, nativePort] = [await freePort(), await freePort()];
  const common = {
    PRAEFORMA_LOCAL_MODE: '1',
    PRAEFORMA_PUBLIC_URL: PUBLIC_URL,
    PRAEFORMA_ALLOWED_ORIGINS: VIEWER,
    PRAEFORMA_LOCAL_DB: dbPath,
    EXCUBITOR_SERVICE_VERSION: '',
    PRAEFORMA_SERVICE_VERSION: '',
    npm_package_version: '',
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
  console.log(`${cases.length - failures}/${cases.length} matched`);
} catch (e) {
  failures += 1;
  console.error(String(e?.stack ?? e));
  for (const c of children) console.error(`--- ${c.label} log ---\n${c.log()}`);
} finally {
  for (const c of children) c.kill('SIGTERM');
  await new Promise((r) => setTimeout(r, 300));
  rmSync(work, { recursive: true, force: true });
}
process.exit(failures === 0 ? 0 : 1);
