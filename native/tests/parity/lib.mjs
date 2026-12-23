// 突き合わせスクリプト (local-parity.mjs / write-parity.mjs) が共有する部品:
// 空きポート・生のパスを送る HTTP・子プロセス・使い捨ての Postgres クラスタ・migrate。
import { createRequire } from 'node:module';
import { execFileSync, spawn } from 'node:child_process';
import { chmodSync, chownSync, existsSync, mkdirSync, readdirSync, rmSync, statSync } from 'node:fs';
import { request } from 'node:http';
import { createServer } from 'node:net';
import { tmpdir } from 'node:os';
import { basename, dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

export const repoRoot = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..', '..');
export const serverRequire = createRequire(join(repoRoot, 'server', 'package.json'));

// サーバに渡すポート。空いた番号を聞いてから起動するまでの間に、代役や別の接続が同じ番号を取ることがあるので、
// OS が自動で配る範囲 (Linux は 32768 から) の外から選び、同じ実行の中でも、並べて走らせた別の検査とも重ならないように印を置く
const portMarks = join(tmpdir(), 'pf-parity-ports');
const marked = [];
process.once('exit', () => { for (const mark of marked) rmSync(mark, { recursive: true, force: true }); });
function markPort(port) {
  mkdirSync(portMarks, { recursive: true });
  const mark = join(portMarks, String(port));
  // 落ちた検査が残した印は 1 時間で無効にする
  if (existsSync(mark) && Date.now() - statSync(mark).mtimeMs > 3_600_000) rmSync(mark, { recursive: true, force: true });
  try { mkdirSync(mark); } catch { return false; }
  marked.push(mark);
  return true;
}
function canListen(port) {
  return new Promise((ok) => {
    const s = createServer();
    s.once('error', () => ok(false));
    s.listen(port, () => s.close(() => ok(true))); // 全部のアドレスで聞けること
  });
}
export async function freePort() {
  for (let i = 0; i < 200; i += 1) {
    const port = 20_000 + Math.floor(Math.random() * 12_000);
    if (await canListen(port) && markPort(port)) return port;
  }
  throw new Error('no free port');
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
      // 応えたのが自分の起動したサーバであること (同じ番号で別のサーバが応えていないか) を、待ち受けのログで確かめる
      if (res.status === 200 && child.log().includes(`listening on http://localhost:${port}`)) return;
    } catch { /* まだ待ち受けていない */ }
    await new Promise((r) => setTimeout(r, 250));
  }
  throw new Error(`${name} did not become healthy`);
}

export function start(name, command, args, env) {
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
let pgBindirOption;
function pgBindir() {
  if (pgBindirOption) return pgBindirOption;
  if (process.platform === 'win32') {
    if (process.env.PGBIN) return process.env.PGBIN; // GitHub の Windows ランナーにある変数
    throw new Error('--pg-bindir <PostgreSQL の bin フォルダ> を指定してください');
  }
  const base = '/usr/lib/postgresql';
  if (existsSync(base)) {
    const versions = readdirSync(base).filter((v) => existsSync(join(base, v, 'bin', 'initdb'))).sort((a, b) => Number(b) - Number(a));
    if (versions.length) return join(base, versions[0], 'bin');
  }
  return dirname(execFileSync('which', ['initdb']).toString().trim());
}
// PostgreSQL の道具 (pg_dump など) のパス。startPostgres の後に使う
export const pgTool = (name) => join(pgBindir(), process.platform === 'win32' ? `${name}.exe` : name);
const asRoot = process.getuid?.() === 0;
function pgRun(bin, args, stdio = 'pipe') {
  const cmd = pgTool(bin);
  return asRoot ? execFileSync('runuser', ['-u', 'postgres', '--', cmd, ...args], { stdio })
    : execFileSync(cmd, args, { stdio });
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
  // 出力は log へ。Windows では起動した postgres が親のパイプを握り続けるので、つながない
  pgRun('pg_ctl', ['-D', data, '-l', join(dir, 'postgres.log'), '-w', 'start',
    '-o', `-p ${port} -c unix_socket_directories= -c listen_addresses=127.0.0.1 -c fsync=off`], 'ignore');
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

/**
 * 偽 CLI のファイルの置き場所。Linux は渡したパスそのもの。Windows は拡張子の無いスクリプトを起動できないので、
 * claude・codex を npm で入れたときの入り口 (両方の版が、シェルを通さずに node で起動する) に置く。
 */
export function cliFile(bin) {
  if (process.platform !== 'win32') return bin;
  const entry = { claude: ['@anthropic-ai', 'claude-code', 'cli.js'], codex: ['@openai', 'codex', 'bin', 'codex.js'] }[basename(bin)];
  if (!entry) throw new Error(`fake CLI must be named claude or codex: ${bin}`);
  const file = join(dirname(bin), 'node_modules', ...entry);
  mkdirSync(dirname(file), { recursive: true });
  return file;
}

// npm run migrate -w server と同じ (server/ で migrations/ を読む)
export function migrate(url) {
  execFileSync(process.execPath, ['--import', 'tsx', 'scripts/migrate.ts'],
    { cwd: join(repoRoot, 'server'), env: { ...process.env, PRAEFORMA_DATABASE_URL: url }, stdio: 'pipe' });
}

