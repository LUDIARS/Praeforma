// 突き合わせスクリプト (local-parity.mjs / write-parity.mjs) が共有する部品:
// 空きポート・生のパスを送る HTTP・子プロセス・使い捨ての Postgres クラスタ・migrate。
import { createRequire } from 'node:module';
import { execFileSync, spawn } from 'node:child_process';
import { chmodSync, chownSync, existsSync, mkdirSync, readdirSync } from 'node:fs';
import { request } from 'node:http';
import { createServer } from 'node:net';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

export const repoRoot = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..', '..');
export const serverRequire = createRequire(join(repoRoot, 'server', 'package.json'));

export function freePort() {
  return new Promise((ok, ng) => {
    const s = createServer();
    s.once('error', ng);
    s.listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => ok(port)); });
  });
}

// fetch は URL の ".." を潰すので、生のパスを送れる node:http を使う。
export function send(port, method, path, headers, body) {
  return new Promise((ok, ng) => {
    // 毎回新しい接続にする。@hono/node-server は読まなかった本文のある接続を 500 ms 後に閉じるので、
    // keep-alive で使い回すと次の要求が閉じかけの接続に乗って socket hang up になる
    const req = request({ host: '127.0.0.1', port, method, path, headers, agent: false }, (res) => {
      const chunks = [];
      res.on('data', (c) => chunks.push(c));
      res.on('end', () => {
        const bytes = Buffer.concat(chunks);
        ok({ status: res.statusCode, headers: res.headers, bytes, body: bytes.toString('utf8') });
      });
    });
    req.on('error', ng);
    req.setTimeout(10_000, () => req.destroy(new Error(`timeout ${method} ${path}`)));
    req.end(body);
  });
}

export async function waitHealthy(port, child, name) {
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

// A developer shell can enable management events (writes then stay on Node),
// sync or a different native endpoint. Only use Pf/Cc settings from the fixture.
// Fold case before merging because Windows treats environment names case-insensitively.
function fixtureEnv(env) {
  const inherited = Object.entries(process.env).filter(([key]) => !/^(PRAEFORMA_|CONCORDIA_)/i.test(key));
  return { ...Object.fromEntries(inherited), ...env };
}

export function start(name, command, args, env) {
  const child = spawn(command, args, { cwd: repoRoot, env: fixtureEnv(env), stdio: ['ignore', 'pipe', 'pipe'] });
  let log = '';
  child.stdout.on('data', (d) => { log += d; });
  child.stderr.on('data', (d) => { log += d; });
  child.log = () => log;
  child.label = name;
  return child;
}

// 使い捨ての Postgres クラスタ (trust 認証・127.0.0.1 だけ)。資格情報は持たない。
// root では initdb が動かないので postgres ユーザで動かす。
let pgBindirOption;
function pgBindir() {
  if (pgBindirOption) return pgBindirOption;
  if (process.platform === 'win32') throw new Error('Pass --pg-bindir with the PostgreSQL server bin directory');
  const base = '/usr/lib/postgresql';
  if (existsSync(base)) {
    const versions = readdirSync(base).filter((v) => existsSync(join(base, v, 'bin', 'initdb'))).sort((a, b) => Number(b) - Number(a));
    if (versions.length) return join(base, versions[0], 'bin');
  }
  return dirname(execFileSync('which', ['initdb']).toString().trim());
}
const asRoot = process.getuid?.() === 0;
function pgRun(bin, args) {
  const cmd = join(pgBindir(), process.platform === 'win32' ? bin + '.exe' : bin);
  return asRoot ? execFileSync('runuser', ['-u', 'postgres', '--', cmd, ...args], { stdio: 'pipe' })
    : execFileSync(cmd, args, { stdio: 'pipe' });
}
export async function startPostgres(dir, bindir) {
  pgBindirOption = bindir;
  const data = join(dir, 'data');
  mkdirSync(dir, { recursive: true });
  if (asRoot) {
    const uid = Number(execFileSync('id', ['-u', 'postgres']).toString());
    const gid = Number(execFileSync('id', ['-g', 'postgres']).toString());
    chmodSync(dirname(dir), 0o711); // mkdtemp は 0700 なので postgres ユーザが中へ入れない
    chownSync(dir, uid, gid);
  }
  pgRun('initdb', ['-D', data, '-U', 'pf', '--auth=trust', '-E', 'UTF8', process.platform === 'win32' ? '--locale=C' : '--locale=C.UTF-8']);
  const port = await freePort();
  pgRun('pg_ctl', ['-D', data, '-l', join(dir, 'postgres.log'), '-w', 'start',
    '-o', `-p ${port} -c unix_socket_directories= -c listen_addresses=127.0.0.1 -c fsync=off`]);
  const { Client } = serverRequire('pg');
  const admin = new Client({ connectionString: `postgres://pf@127.0.0.1:${port}/postgres` });
  await admin.connect();
  await admin.query('CREATE DATABASE praeforma');
  await admin.end();
  const urlOf = (name) => `postgres://pf@127.0.0.1:${port}/${name}`;
  return {
    url: urlOf('praeforma'),
    // 別の DB を作る (書き込みの突き合わせは Node・C++ ごとに DB を分ける)
    async createDatabase(name) {
      const c = new Client({ connectionString: urlOf('postgres') });
      await c.connect();
      await c.query(`CREATE DATABASE ${name}`);
      await c.end();
      return urlOf(name);
    },
    stop: () => pgRun('pg_ctl', ['-D', data, '-m', 'fast', '-w', 'stop']),
  };
}

// npm run migrate -w server と同じ (server/ で migrations/ を読む)
export function migrate(url) {
  execFileSync(process.execPath, ['--import', 'tsx', 'scripts/migrate.ts'],
    { cwd: join(repoRoot, 'server'), env: fixtureEnv({ PRAEFORMA_DATABASE_URL: url }), stdio: 'pipe' });
}

