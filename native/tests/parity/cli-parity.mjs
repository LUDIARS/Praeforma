#!/usr/bin/env node
// 一回限りのコマンド (migrate・db-init・snapshot) の突き合わせ。使い捨ての Postgres に Node 版と C++ 版を別々に当て、
// 画面の出力・終了コード・できた表と権限・書いたファイルを比べる。
//
//   node native/tests/parity/cli-parity.mjs --native <praeforma-native> [--pg-bindir <dir>]
import { execFileSync, spawn } from 'node:child_process';
import { mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { join, relative, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { parseArgs } from 'node:util';
import { pgTool, repoRoot, serverRequire, startPostgres } from './lib.mjs';

const { values } = parseArgs({ options: { native: { type: 'string' }, 'pg-bindir': { type: 'string' } } });
if (!values.native) {
  console.error('usage: cli-parity.mjs --native <path to praeforma-native> [--pg-bindir <dir>]');
  process.exit(2);
}
const native = resolve(values.native);
const { Client } = serverRequire('pg');
let failures = 0;
let checks = 0;
function same(name, node, cpp) {
  checks += 1;
  const [a, b] = [node, cpp].map((v) => (typeof v === 'string' ? v : JSON.stringify(v, null, 1)));
  if (a === b) { console.log(`ok   ${name}`); return; }
  failures += 1;
  const [x, y] = [a.split('\n'), b.split('\n')];
  const at = x.findIndex((line, i) => line !== y[i]);
  console.log(`FAIL ${name}\n  node:   ${x.slice(Math.max(0, at), at + 4).join('\n          ')}\n  native: ${y.slice(Math.max(0, at), at + 4).join('\n          ')}`);
}
function expect(name, ok, detail = '') {
  checks += 1;
  if (ok) { console.log(`ok   ${name}`); return; }
  failures += 1;
  console.log(`FAIL ${name} ${detail}`);
}

// 手元の接続先・token を持ち込まない
function run(command, args, env, cwd = repoRoot) {
  const base = Object.fromEntries(Object.entries(process.env).filter(([key]) => !/^PRAEFORMA_/i.test(key)));
  return new Promise((ok, ng) => {
    const child = spawn(command, args, { cwd, env: { ...base, PRAEFORMA_REPO_ROOT: repoRoot, ...env }, stdio: ['ignore', 'pipe', 'pipe'] });
    const out = { code: null, stdout: '', stderr: '' };
    child.stdout.setEncoding('utf8').on('data', (d) => { out.stdout += d; });
    child.stderr.setEncoding('utf8').on('data', (d) => { out.stderr += d; });
    child.once('error', ng);
    child.once('close', (code) => ok({ code, stdout: out.stdout.replaceAll('\r\n', '\n'), stderr: out.stderr.replaceAll('\r\n', '\n') }));
  });
}
const serverDir = join(repoRoot, 'server');
const runner = {
  node: {
    migrate: (env) => run(process.execPath, ['--import', 'tsx', 'scripts/migrate.ts'], env, serverDir),
    dbInit: (env) => run(process.execPath, ['--import', 'tsx', 'scripts/db-init.ts'], env, serverDir),
    snapshot: (args, env) => run(process.execPath, [join(serverDir, 'scripts', 'pf-snapshot.ts'), ...args], env),
  },
  native: {
    migrate: (env) => run(native, ['migrate'], env),
    dbInit: (env) => run(native, ['db-init'], env),
    snapshot: (args, env) => run(native, ['snapshot', ...args], env),
  },
};
const modes = ['node', 'native'];

async function query(url, sql) {
  const client = new Client({ connectionString: url });
  await client.connect();
  try { return (await client.query(sql)).rows; } finally { await client.end(); }
}
// pg_dump は実行ごとに変わる \restrict の合い言葉と、版の行を出す
const schemaOf = (url) => execFileSync(pgTool('pg_dump'), ['--schema-only', url], { encoding: 'utf8', maxBuffer: 1 << 28 })
  .split(/\r?\n/).filter((line) => !/^\\(un)?restrict |^-- Dumped/.test(line)).join('\n');

async function migrateCases(pg, work) {
  const got = {};
  for (const mode of modes) {
    const url = await pg.createDatabase(`cli_migrate_${mode}`);
    const env = { PRAEFORMA_DATABASE_URL: url };
    const first = await runner[mode].migrate(env);
    const schema = schemaOf(url);
    const second = await runner[mode].migrate(env);
    // 途中まで当たった DB: 記録だけを消すと、もう在るものを飛ばしながら当て直す
    await query(url, 'DELETE FROM schema_migrations');
    const again = await runner[mode].migrate(env);
    const versions = await query(url, 'SELECT version FROM schema_migrations ORDER BY version');
    got[mode] = { first, schema, second, again, versions, schemaAgain: schemaOf(url) };
  }
  const { node, native: cpp } = got;
  expect('migrate: Node 版が全部当てられる (前提)', node.first.code === 0 && node.schema.includes('CREATE TABLE public.projects'), node.first.stderr);
  same('migrate: 新しい DB の出力', node.first, cpp.first);
  same('migrate: できた表・索引・関数・トリガー', node.schema, cpp.schema);
  same('migrate: 2 回目は何もしない', node.second, cpp.second);
  same('migrate: 記録を消した DB への当て直し', node.again, cpp.again);
  same('migrate: 適用済みの記録', node.versions, cpp.versions);
  same('migrate: 当て直した後の表', node.schemaAgain, cpp.schemaAgain);

  // 作り物の migration: もう在る・もう無いの失敗を飛ばす、番号順に当てる、飛ばせない失敗で止まる
  const root = join(work, 'fake-repo');
  mkdirSync(join(root, 'web'), { recursive: true });
  mkdirSync(join(root, 'server', 'migrations'), { recursive: true });
  writeFileSync(join(root, 'server', 'package.json'), '{}');
  const write = (name, sql) => writeFileSync(join(root, 'server', 'migrations', name), sql);
  write('001_a.sql', '\ufeff-- 見出し\r\nCREATE TABLE a (id int PRIMARY KEY, note text);\r\nCREATE TABLE\t a (\n  id int,\n  備考 text -- 😀 とても長い説明を書いて、先頭の六十文字で切れるところを確かめる\n);\nINSERT INTO a VALUES (1, \'x;\');\nINSERT INTO a VALUES (1, \'y\');\nDROP TABLE no_such;\nALTER TABLE a ADD COLUMN note text;\n');
  write('002_b.sql', 'CREATE INDEX i ON a (note);\nCREATE INDEX i ON a (note);\nDROP TYPE no_such_type;\nSELECT 1; SELECT 2;\n');
  write('003_c.sql', "INSERT INTO a VALUES (2, 'before');\nINSERT INTO a VALUES ('not a number', 'z');\nINSERT INTO a VALUES (3, 'after');\n");
  write('004_d.sql', 'CREATE TABLE never (id int);\n');
  write('README.md', 'これは SQL ではない');
  const tsx = pathToFileURL(serverRequire.resolve('tsx')).href;
  const fake = {};
  for (const mode of modes) {
    const url = await pg.createDatabase(`cli_fake_${mode}`);
    const env = { PRAEFORMA_DATABASE_URL: url, PRAEFORMA_REPO_ROOT: root };
    const result = mode === 'node'
      ? await run(process.execPath, ['--import', tsx, join(serverDir, 'scripts', 'migrate.ts')], env, join(root, 'server'))
      : await run(native, ['migrate'], env);
    fake[mode] = { code: result.code, stdout: result.stdout, schema: schemaOf(url), rows: await query(url, 'SELECT * FROM a ORDER BY id'), versions: await query(url, 'SELECT version FROM schema_migrations ORDER BY 1') };
  }
  expect('migrate: 飛ばす文と止まる文がある (前提)', fake.node.code === 1 && fake.node.stdout.split('[skip ').length === 7 && fake.node.versions.length === 2, JSON.stringify(fake.node));
  for (const key of Object.keys(fake.node)) same(`migrate: 作り物の migration の ${key}`, fake.node[key], fake.native[key]);

  // 壊れた接続先で
  for (const mode of modes) {
    const bad = await runner[mode].migrate({ PRAEFORMA_DATABASE_URL: pg.url.replace(/\/[^/]*$/, '/no_such_db') });
    expect(`migrate: 接続できなければ 1 で終わる (${mode})`, bad.code === 1 && bad.stderr.startsWith('[migrate] failed'), JSON.stringify(bad));
  }
}

async function dbInitCases(pg) {
  const admin = pg.url.replace(/\/[^/]*$/, '/postgres');
  const got = {};
  for (const mode of modes) {
    const name = `cli_init_${mode}`;
    const env = { PRAEFORMA_DB_ADMIN_URL: admin, PRAEFORMA_DATABASE_URL: pg.url.replace(/\/\/.*@/, `//${name}:p%40ss%27w%5Crd@`).replace(/\/[^/]*$/, `/${name}`) };
    const clean = (v) => JSON.parse(JSON.stringify(v).replaceAll(name, '<name>'));
    const first = clean(await runner[mode].dbInit(env));
    const second = clean(await runner[mode].dbInit(env));
    const role = clean(await query(admin, `SELECT rolname, rolcanlogin, rolsuper, rolcreatedb, rolcreaterole FROM pg_roles WHERE rolname = '${name}'`));
    const database = clean(await query(admin, `SELECT datname, pg_get_userbyid(datdba) AS owner, datacl::text AS acl FROM pg_database WHERE datname = '${name}'`));
    const schema = clean(await query(admin.replace(/\/[^/]*$/, `/${name}`), "SELECT nspacl::text AS acl FROM pg_namespace WHERE nspname = 'public'"));
    // password は scram で塩が違うので、同じ平文から作り直した md5 で比べる
    await query(admin, "ALTER SYSTEM SET password_encryption = 'md5'");
    await query(admin, 'SELECT pg_reload_conf()');
    got[mode] = { first, second, role, database, schema };
  }
  // md5 にしてから別の名前でもう一度作り、password が URL の復号した値になっているかを見る
  const { createHash } = await import('node:crypto');
  await new Promise((r) => setTimeout(r, 500));
  for (const mode of modes) {
    const name = `cli_pw_${mode}`;
    await runner[mode].dbInit({ PRAEFORMA_DB_ADMIN_URL: admin, PRAEFORMA_DATABASE_URL: `postgres://${name}:p%40ss%27w%5Crd@h/${name}` });
    const [row] = await query(admin, `SELECT rolpassword FROM pg_authid WHERE rolname = '${name}'`);
    expect(`db-init: password は URL を復号した値 (${mode})`, row?.rolpassword === `md5${createHash('md5').update(`p@ss'w\\rd${name}`).digest('hex')}`);
  }
  const { node, native: cpp } = got;
  // 続けて打つコマンドの案内だけは、それぞれの版のものを出す
  const guide = (r) => ({ ...r, stdout: r.stdout.replace(/続けて .* を実行してください/, '続けて <migrate> を実行してください') });
  expect('db-init: Node 版が作れる (前提)', node.first.code === 0 && node.role.length === 1, node.first.stderr);
  same('db-init: 初回の出力', guide(node.first), guide(cpp.first));
  same('db-init: 2 回目は何も作らない', guide(node.second), guide(cpp.second));
  same('db-init: role', node.role, cpp.role);
  same('db-init: database の持ち主と権限', node.database, cpp.database);
  same('db-init: public スキーマの権限', node.schema, cpp.schema);

  const bad = [
    {},
    { PRAEFORMA_DB_ADMIN_URL: 'https://a/b' },
    { PRAEFORMA_DB_ADMIN_URL: admin, PRAEFORMA_DATABASE_URL: 'postgres://bad-role:secret-pw@h/db' },
    { PRAEFORMA_DB_ADMIN_URL: admin, PRAEFORMA_DATABASE_URL: 'postgres://role:@h/db' },
  ];
  for (const [i, env] of bad.entries()) same(`db-init: 断る設定 ${i + 1}`, await runner.node.dbInit(env), await runner.native.dbInit(env));
}

function tree(dir) {
  const out = {};
  const walk = (at) => {
    for (const name of readdirSync(at).sort()) {
      const path = join(at, name);
      if (statSync(path).isDirectory()) walk(path);
      else out[relative(dir, path).replaceAll('\\', '/')] = readFileSync(path, 'utf8');
    }
  };
  walk(dir);
  return out;
}

async function snapshotCases(work) {
  const D = '.praeforma';
  const manifest = (files) => JSON.stringify({ format: 1, project: 'デモ', specVersion: '1.0.0', files });
  const good = [
    { path: `${D}/manifest.json`, content: manifest([`${D}/model.json`, `${D}/sub/a.md`]) },
    { path: `${D}/model.json`, content: '{"名前":"光の塔 😀"}\n' },
    { path: `${D}/sub/a.md`, content: '# 仕様\n' },
  ];
  const seen = [];
  const replies = {
    P1: [200, JSON.stringify({ files: good })],
    escape: [200, JSON.stringify({ files: [{ path: `${D}/../x`, content: '' }] })],
    shape: [200, JSON.stringify({ files: [{ path: 1 }] })],
    gone: [404, '{"error":"project_not_found"}'],
  };
  const server = createServer((req, res) => {
    seen.push([req.method, req.url, req.headers.accept, req.headers.authorization ?? null]);
    const [status, body] = replies[req.url.split('/')[3]] ?? [500, ''];
    res.writeHead(status, { 'content-type': 'application/json' }).end(body);
  });
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  const url = `http://127.0.0.1:${server.address().port}`;
  try {
    const got = {};
    for (const mode of modes) {
      seen.length = 0;
      const records = {};
      const dir = join(work, `写し ${mode}`); // 日本語と空白を含む作業ツリー
      mkdirSync(join(dir, D), { recursive: true });
      records.first = await runner[mode].snapshot(['--project', 'P1', '--url', `${url}/`, '--dir', dir], {});
      records.tree = tree(dir);
      // 前回生成して今回無いもの・人が置いたもの・写しの外を指す記録
      writeFileSync(join(dir, D, 'old.md'), 'old');
      writeFileSync(join(dir, D, 'memo.md'), '人のメモ');
      writeFileSync(join(dir, 'keep.txt'), 'keep');
      writeFileSync(join(dir, D, 'manifest.json'), manifest([`${D}/old.md`, `${D}/gone.md`, '../keep.txt', `${D}/../keep.txt`, `${D}/model.json`]));
      records.second = await runner[mode].snapshot(['--project', 'P1', '--url', url, '--dir', dir], { PRAEFORMA_TOKEN: 'fixture' });
      records.treeAfter = tree(dir);
      for (const project of ['escape', 'shape', 'gone', '../x']) records[project] = await runner[mode].snapshot(['--project', project, '--url', url, '--dir', dir], {});
      records.noUrl = await runner[mode].snapshot(['--project', 'P1'], {});
      records.badUrl = await runner[mode].snapshot(['--project', 'P1', '--url', `${url}/?x=1`], {});
      records.badArg = await runner[mode].snapshot(['--project'], {});
      records.unchanged = tree(dir);
      records.requests = seen.map((r) => [...r]);
      got[mode] = records;
    }
    expect('snapshot: Node 版が書き出せる (前提)', got.node.first.code === 0 && Object.keys(got.node.tree).length === 3, got.node.first.stderr);
    expect('snapshot: 人が置いたファイルを残す (前提)', got.node.treeAfter[`${D}/memo.md`] === '人のメモ' && !(`${D}/old.md` in got.node.treeAfter));
    for (const key of Object.keys(got.node)) same(`snapshot: ${key}`, got.node[key], got.native[key]);
  } finally {
    server.close();
  }
}

const work = mkdtempSync(join(tmpdir(), 'pf-cli-parity-'));
let pg;
try {
  pg = await startPostgres(join(work, 'pg'), values['pg-bindir']);
  await Promise.all([migrateCases(pg, work), snapshotCases(work)]);
  await dbInitCases(pg);
} catch (e) {
  failures += 1;
  console.error(String(e?.stack ?? e));
} finally {
  try { pg?.stop(); } catch (e) { console.error(`pg_ctl stop failed: ${e}`); }
  rmSync(work, { recursive: true, force: true });
}
console.log(`${checks - Math.min(failures, checks)}/${checks} matched (cli)`);
process.exit(failures === 0 ? 0 : 1);
