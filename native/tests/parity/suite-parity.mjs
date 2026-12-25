#!/usr/bin/env node
// 担当ごとの突き合わせ (suites/NN-*.mjs)。同じ手順を、それぞれ空の DB で次の構成に流し、記録を比べる:
//   node   = Node 版だけ
//   native = praeforma-native に直接 (SDK・Unity・段6 と同じ。下ごしらえだけ同じ DB の Node 版で作る)
//   fwd    = PRAEFORMA_NATIVE_URL で native へ転送する Node 版 (移行中の構成。個人用モードだけ)
//
//   node native/tests/parity/suite-parity.mjs --native <praeforma-native> [--only 04,09] [--pg-bindir <dir>]
//   PF_PARITY_SHOW=1 で Node 版の記録をすべて出す
//
// suite の形 (suites/00-sdk.mjs が見本):
//   export default {
//     name: '04-notion-sync',
//     multiUser: false,            // true なら複数人モード (Cernere は代役。kit.cernere.token(...))。fwd は無い
//     modes: ['node', 'native', 'fwd'],
//     async setup({ work, mode, multiUser, databaseUrl }) { return { env, helperEnv, originMap, replace, cleanup, ...好きな値 } },
//       // env: 比べる側のサーバの環境変数。helperEnv: 下ごしらえ用の Node だけの上書き (背景処理を二重に動かさないため)
//       // originMap: { 'https://api.notion.com': 代役の url } — 接続先がコードに固定されている外部を代役へ向ける (Node・C++ の両方)
//       // replace: 構成ごとに変わる値 → 記号の Map (代役の URL など)。返した値は run の kit.setup で読める
//     async run(kit) { ... kit.seed / kit.request / kit.record / kit.dump ... },
//   }
import { mkdirSync, mkdtempSync, readdirSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { parseArgs } from 'node:util';
import { fakeCernere, JSON_HEADERS, Kit, makeNormalizer, PUBLIC_URL } from './kit.mjs';
import { freePort, migrate, repoRoot, send, serverRequire, start, startPostgres, waitHealthy } from './lib.mjs';

const { values } = parseArgs({ options: { native: { type: 'string' }, only: { type: 'string' }, 'pg-bindir': { type: 'string' } } });
if (!values.native) {
  console.error('usage: suite-parity.mjs --native <path to praeforma-native> [--only NN,NN] [--pg-bindir <dir>]');
  process.exit(2);
}

// 手元の環境変数 (本物の接続先・token) を持ち込まない。suite の env で必要なものだけ足す
const CLEARED = ['ANATOMIA_URL', 'CONCORDIA_URL', 'PRAEFORMA_ACTIO_URL', 'PRAEFORMA_ACTIO_CLIENT_ID', 'PRAEFORMA_ACTIO_CLIENT_SECRET',
  'PRAEFORMA_ANATOMIA_URL', 'PRAEFORMA_ANATOMIA_TOKEN', 'PRAEFORMA_CC_URL', 'PRAEFORMA_CC_TOKEN', 'PRAEFORMA_NOTION_TOKEN',
  'PRAEFORMA_NATIVE_URL', 'PRAEFORMA_ALLOWED_ORIGINS', 'EXCUBITOR_SERVICE_VERSION', 'PRAEFORMA_SERVICE_VERSION', 'npm_package_version',
  'ANTHROPIC_API_KEY', 'OPENAI_API_KEY', 'PRAEFORMA_TEST_ORIGIN_MAP'];

async function runMode(suite, mode, pg, base) {
  const work = join(base, `${suite.name}-${mode}`);
  mkdirSync(work, { recursive: true });
  const url = await pg.createDatabase(`s_${suite.name.replaceAll(/[^a-z0-9]/g, '_')}_${mode}`);
  migrate(url);
  const multiUser = Boolean(suite.multiUser);
  const cernere = multiUser ? await fakeCernere() : null;
  const setup = (await suite.setup?.({ work, mode, multiUser, databaseUrl: url })) ?? {};
  const [nodePort, nativePort] = [await freePort(), await freePort()];
  const common = {
    ...Object.fromEntries(CLEARED.map((name) => [name, undefined])),
    PRAEFORMA_LOCAL_MODE: multiUser ? '0' : '1',
    PRAEFORMA_LOCAL_STORAGE: 'postgres',
    PRAEFORMA_DATABASE_URL: url,
    PRAEFORMA_PUBLIC_URL: PUBLIC_URL,
    PRAEFORMA_GIT_REPOS_ROOT: join(work, 'no-repos'),
    PRAEFORMA_CLAUDE_BIN: join(work, 'no-claude'),
    PRAEFORMA_CODEX_BIN: join(work, 'no-codex'),
    PRAEFORMA_REPO_ROOT: repoRoot,
    ...(cernere ? { CERNERE_BASE_URL: cernere.url } : {}),
    ...(setup.originMap ? { PRAEFORMA_TEST_ORIGIN_MAP: Object.entries(setup.originMap).map((pair) => pair.join('=')).join(',') } : {}),
    ...setup.env,
  };
  const children = [];
  const { Client } = serverRequire('pg');
  const db = new Client({ connectionString: url });
  try {
    await db.connect();
    if (mode !== 'node') {
      const native = start(`native(${mode})`, resolve(values.native), [], { ...common, PRAEFORMA_PORT: String(nativePort) });
      children.push(native);
      await waitHealthy(nativePort, native, `native(${mode})`);
    }
    const nodeEnv = { ...common, PRAEFORMA_PORT: String(nodePort) };
    if (mode === 'fwd') nodeEnv.PRAEFORMA_NATIVE_URL = `http://127.0.0.1:${nativePort}`;
    if (mode === 'native') Object.assign(nodeEnv, setup.helperEnv);
    const entry = multiUser ? 'server/src/index.ts' : 'server/src/local.ts';
    const node = start(`node(${mode})`, process.execPath,
      ['--import', 'tsx', ...(setup.originMap ? ['--import', new URL('./fetch-map.mjs', import.meta.url).href] : []), entry], nodeEnv);
    children.push(node);
    await waitHealthy(nodePort, node, `node(${mode})`);
    const targetPort = mode === 'native' ? nativePort : nodePort;
    // Windows のパスは、JSON の中では \ が重なる (JSON の中の JSON ではさらに重なる)
    const inJson = (text) => JSON.stringify(text).slice(1, -1);
    const replace = new Map([[`127.0.0.1:${targetPort}`, '<server>'], [`localhost:${targetPort}`, '<server>'], [inJson(inJson(work)), '<work>'], [inJson(work), '<work>'], [work, '<work>'],
      ...(setup.replace ?? [])]);
    if (cernere) {
      // 公開鍵の取得は起動と並んで走る。届くまでは正しい token も 401 になるので待つ
      const authorization = `Bearer ${await cernere.token('warm-up')}`;
      for (const port of new Set([nodePort, targetPort])) {
        for (let i = 0; (await send(port, 'GET', '/api/auth/me', { authorization })).status !== 200; i += 1) {
          if (i > 200) throw new Error('the public key was not loaded');
          await new Promise((ok) => setTimeout(ok, 25));
        }
      }
    }
    const kit = new Kit({ mode, multiUser, nodePort, targetPort, db, databaseUrl: url, work, normalize: makeNormalizer(replace), headers: JSON_HEADERS });
    Object.assign(kit, { setup, cernere });
    await suite.run(kit);
    if (mode === 'fwd' && !node.log().includes('native forward')) throw new Error('fwd did not enable the native forward');
    // 起動しただけ・502 で落ちただけを見落とさない
    for (const child of children) if (child.exitCode !== null) throw new Error(`${child.label} exited (${child.exitCode})`);
    return kit;
  } catch (e) {
    throw new Error(`${e?.stack ?? e}\n${children.map((c) => `--- ${c.label} log ---\n${c.log().slice(-4000)}`).join('\n')}`);
  } finally {
    await db.end().catch(() => {});
    const exits = children.map((c) => new Promise((ok) => { if (c.exitCode !== null) ok(); else c.once('exit', ok); }));
    for (const c of children) c.kill('SIGTERM');
    await Promise.race([Promise.all(exits), new Promise((ok) => setTimeout(ok, 3000))]);
    for (const c of children) if (c.exitCode === null) c.kill('SIGKILL');
    await setup.cleanup?.();
    cernere?.close();
  }
}

async function runSuite(suite, pg, base) {
  const modes = suite.modes ?? (suite.multiUser ? ['node', 'native'] : ['node', 'native', 'fwd']);
  const kits = await Promise.all(modes.map((mode) => runMode(suite, mode, pg, base)));
  const expected = kits[0].transcript;
  let failures = 0;
  for (const kit of kits.slice(1)) {
    let diffs = 0;
    for (let i = 0; i < Math.max(expected.length, kit.transcript.length); i += 1) {
      if (expected[i] === kit.transcript[i]) continue;
      diffs += 1;
      if (diffs <= 20) console.log(`FAIL ${suite.name} ${kit.mode} line ${i + 1}\n  node:   ${expected[i]?.slice(0, 1500)}\n  ${kit.mode}: ${kit.transcript[i]?.slice(0, 1500)}`);
    }
    if (diffs === 0) console.log(`ok   ${suite.name} ${kit.mode}: ${kit.count} responses, ${expected.length} lines matched`);
    failures += diffs;
  }
  if (process.env.PF_PARITY_SHOW) console.log(expected.join('\n'));
  return failures;
}

const only = values.only?.split(',').map((v) => v.trim());
const dir = fileURLToPath(new URL('./suites/', import.meta.url));
const files = readdirSync(dir).filter((f) => f.endsWith('.mjs') && (!only || only.some((prefix) => f.startsWith(prefix)))).sort();
if (files.length === 0) {
  console.error('no suites selected');
  process.exit(2);
}
const base = mkdtempSync(join(tmpdir(), 'pf-suite-parity-'));
let pg = null;
let failures = 0;
try {
  pg = await startPostgres(join(base, 'pg'), values['pg-bindir']);
  for (const file of files) {
    const loaded = (await import(pathToFileURL(join(dir, file)).href)).default;
    for (const suite of Array.isArray(loaded) ? loaded : [loaded]) {
      try {
        failures += await runSuite(suite, pg, base);
      } catch (e) {
        failures += 1;
        console.log(`FAIL ${suite.name}: ${e?.message ?? e}`);
      }
    }
  }
} catch (e) {
  failures += 1;
  console.error(String(e?.stack ?? e));
} finally {
  try { pg?.stop(); } catch (e) { console.error(`pg_ctl stop failed: ${e}`); }
  rmSync(base, { recursive: true, force: true });
}
process.exit(failures === 0 ? 0 : 1);
