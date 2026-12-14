#!/usr/bin/env node
// 段2の書き込みを Node 版と praeforma-native で突き合わせる。
// 同じ手順を 3 つの構成で、それぞれ空の DB に流し、応答と最後の DB の行を比べる:
//   node   = Node 版だけ
//   native = praeforma-native に直接 (下ごしらえのプロジェクトだけ同じ DB の Node 版で作る)
//   fwd    = PRAEFORMA_NATIVE_URL で native へ転送する Node 版 (移行中の実際の構成)
// ULID と時刻は毎回変わるので、出てきた順の記号 (<id1> …) と <ts> に置き換えてから比べる。
//
//   node native/tests/parity/write-parity.mjs --native <praeforma-native の実行ファイル> [--pg-bindir <dir>]
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { freePort, migrate, repoRoot, send, serverRequire, start, startPostgres, waitHealthy } from './lib.mjs';

const { values } = parseArgs({ options: { native: { type: 'string' }, 'pg-bindir': { type: 'string' } } });
if (!values.native) {
  console.error('usage: write-parity.mjs --native <path to praeforma-native> [--pg-bindir <PostgreSQL bin dir>]');
  process.exit(2);
}

const PUBLIC_URL = 'https://pf.example.test';
const JSON_HEADERS = { origin: PUBLIC_URL, 'content-type': 'application/json' };

// 手順。各手順は前の手順の応答から id を拾える (ctx)。raw は JSON にせずそのまま送る本文
const steps = [
  { label: 'create root', method: 'POST', path: (c) => `${c.P}/domains`, save: 'root',
    body: { name: 'Root', color: '#112233', required_attrs: [{ name: 'hp', type: 'number', default: 1e21, extra: 1 }, { name: 'kind', type: 'enum', enum: ['a', 'b'] }],
      definition: { kind: 'core', value: '  核  ' }, unknown: true } },
  { label: 'create child', method: 'POST', path: (c) => `${c.P}/domains`, save: 'child',
    body: (c) => ({ name: 'Child', parent_id: c.root, max_count: 3, description: null, icon: 'i', anatomia_domain: 'anat' }) },
  { label: 'create plain', method: 'POST', path: (c) => `${c.P}/domains`, save: 'plain', body: { name: '平文 😀' } },
  { label: 'duplicate name', method: 'POST', path: (c) => `${c.P}/domains`, body: { name: 'Root' } },
  { label: 'parent in other project', method: 'POST', path: (c) => `${c.P}/domains`, body: (c) => ({ name: 'Stray', parent_id: c.otherDomain }) },
  { label: 'empty parent is ignored', method: 'POST', path: (c) => `${c.P}/domains`, save: 'emptyParent', body: { name: 'Empty parent', parent_id: '' } },
  { label: 'not json', method: 'POST', path: (c) => `${c.P}/domains`, raw: 'name=x' },
  { label: 'empty body', method: 'POST', path: (c) => `${c.P}/domains`, raw: '' },
  { label: 'array body', method: 'POST', path: (c) => `${c.P}/domains`, body: [] },
  { label: 'bad fields', method: 'POST', path: (c) => `${c.P}/domains`,
    body: { name: '', color: 'red', max_count: 1.5, required_attrs: [{ name: '', type: 'x' }], definition: { kind: 'core', value: ' ' } } },
  { label: 'int overflow', method: 'POST', path: (c) => `${c.P}/domains`, body: { name: 'Huge', max_count: 1e300 } },
  { label: 'duplicate keys and bom', method: 'POST', path: (c) => `${c.P}/domains`, save: 'dupKeys',
    raw: '\ufeff{"name":"first","name":"Dup keys","max_count":2,"max_count":5}' },
  { label: 'query does not leak into body', method: 'POST', path: (c) => `${c.P}/domains?name=FromQuery`, body: { name: 'FromBody' }, save: 'fromBody' },
  { label: 'no origin', method: 'POST', path: (c) => `${c.P}/domains`, body: { name: 'No origin' }, headers: { 'content-type': 'application/json' } },
  { label: 'other origin', method: 'POST', path: (c) => `${c.P}/domains`, body: { name: 'Other origin' }, headers: { origin: 'https://evil.example.test', 'content-type': 'application/json' } },
  { label: 'project not mine', method: 'POST', path: () => '/api/projects/missing/domains', body: { name: 'x' } },
  { label: 'update child', method: 'PATCH', path: (c) => `${c.P}/domains/${c.child}`,
    body: { name: 'Child 2', parent_id: null, required_attrs: [], max_count: null, color: '#AbCdEf', unknown: 1 } },
  { label: 'update self parent', method: 'PATCH', path: (c) => `${c.P}/domains/${c.child}`, body: (c) => ({ parent_id: c.child }) },
  { label: 'update foreign parent', method: 'PATCH', path: (c) => `${c.P}/domains/${c.child}`, body: (c) => ({ parent_id: c.otherDomain }) },
  { label: 'update parent', method: 'PATCH', path: (c) => `${c.P}/domains/${c.plain}`, body: (c) => ({ parent_id: c.root, description: 'd' }) },
  { label: 'update missing', method: 'PATCH', path: (c) => `${c.P}/domains/missing`, body: { name: 'x' } },
  { label: 'update other project', method: 'PATCH', path: (c) => `${c.P}/domains/${c.otherDomain}`, body: { name: 'hijack' } },
  { label: 'update bad body', method: 'PATCH', path: (c) => `${c.P}/domains/${c.child}`, body: { name: 1, icon: 'x'.repeat(81) } },
  { label: 'update empty', method: 'PATCH', path: (c) => `${c.P}/domains/${c.plain}`, body: {} },
  { label: 'update duplicate name', method: 'PATCH', path: (c) => `${c.P}/domains/${c.plain}`, body: { name: 'Root' } },
  // objects (routes/objects.ts)
  { label: 'object create', method: 'POST', path: (c) => `${c.P}/objects`, save: 'hero',
    body: (c) => ({ domain_id: c.child, label: 'Hero', description: '  trimmed  ', placeholder_color: '#AbCdEf', extra: 1 }) },
  { label: 'object create minimal', method: 'POST', path: (c) => `${c.P}/objects`, save: 'prop',
    body: (c) => ({ domain_id: c.root, label: 'Prop', description: null, parent_object_id: null }) },
  { label: 'object create foreign domain', method: 'POST', path: (c) => `${c.P}/objects`, body: (c) => ({ domain_id: c.otherDomain, label: 'x' }) },
  { label: 'object create bad', method: 'POST', path: (c) => `${c.P}/objects`,
    body: { domain_id: '', label: 'x'.repeat(201), placeholder_shape: 'y'.repeat(41), placeholder_color: 'red', description: 3 } },
  { label: 'object update', method: 'PATCH', path: (c) => `${c.P}/objects/${c.hero}`,
    body: (c) => ({ label: 'Hero 2', parent_object_id: c.prop, placeholder_image_asset_id: 'asset-1', description: null }) },
  { label: 'object update domain', method: 'PATCH', path: (c) => `${c.P}/objects/${c.prop}`, body: (c) => ({ domain_id: c.plain }) },
  { label: 'object update foreign domain', method: 'PATCH', path: (c) => `${c.P}/objects/${c.prop}`, body: (c) => ({ domain_id: c.otherDomain }) },
  { label: 'object update other project', method: 'PATCH', path: (c) => `${c.P}/objects/${c.otherObject}`, body: { label: 'hijack' } },
  { label: 'object update bad', method: 'PATCH', path: (c) => `${c.P}/objects/${c.hero}`, body: { label: '' } },
  { label: 'object update missing', method: 'PATCH', path: (c) => `${c.P}/objects/missing`, body: { label: 'x' } },
  { label: 'attrs replace', method: 'PUT', path: (c) => `${c.P}/objects/${c.hero}/attrs`,
    body: { attrs: [{ key: 'hp', value: 10 }, { key: 'tags', value: ['a', { b: 1.5e21 }] }, { key: 'json text', value: '{"x":1}' }, { key: 'flag', value: false }] } },
  { label: 'attrs replace again', method: 'PUT', path: (c) => `${c.P}/objects/${c.hero}/attrs`, body: { attrs: [{ key: 'hp', value: 11 }] } },
  { label: 'attrs bad', method: 'PUT', path: (c) => `${c.P}/objects/${c.hero}/attrs`, body: { attrs: [{ key: '', value: 1 }, {}] } },
  { label: 'attrs other project', method: 'PUT', path: (c) => `${c.P}/objects/${c.otherObject}/attrs`, body: { attrs: [] } },
  { label: 'attrs null value', method: 'PUT', path: (c) => `${c.P}/objects/${c.prop}/attrs`, body: { attrs: [{ key: 'a', value: 1 }, { key: 'b', value: null }] } },
  { label: 'attrs missing value', method: 'PUT', path: (c) => `${c.P}/objects/${c.prop}/attrs`, body: { attrs: [{ key: 'a' }] } },
  { label: 'attrs duplicate key', method: 'PUT', path: (c) => `${c.P}/objects/${c.prop}/attrs`, body: { attrs: [{ key: 'a', value: 1 }, { key: 'a', value: 2 }] } },
  { label: 'attrs empty', method: 'PUT', path: (c) => `${c.P}/objects/${c.prop}/attrs`, body: { attrs: [] } },
  { label: 'object read', method: 'GET', path: (c) => `${c.P}/objects/${c.hero}` },
  { label: 'object delete other project', method: 'DELETE', path: (c) => `${c.P}/objects/${c.otherObject}` },
  { label: 'object delete', method: 'DELETE', path: (c) => `${c.P}/objects/${c.prop}` },
  { label: 'object delete again', method: 'DELETE', path: (c) => `${c.P}/objects/${c.prop}` },
  { label: 'object update deleted', method: 'PATCH', path: (c) => `${c.P}/objects/${c.prop}`, body: { label: 'x' } },
  { label: 'objects list', method: 'GET', path: (c) => `${c.P}/objects` },
  { label: 'delete child', method: 'DELETE', path: (c) => `${c.P}/domains/${c.child}` },
  { label: 'delete missing', method: 'DELETE', path: (c) => `${c.P}/domains/missing` },
  { label: 'delete other project', method: 'DELETE', path: (c) => `${c.P}/domains/${c.otherDomain}` },
  { label: 'delete parent with child', method: 'DELETE', path: (c) => `${c.P}/domains/${c.root}` },
  { label: 'list after', method: 'GET', path: (c) => `${c.P}/domains` },
];

// ULID と時刻を出てきた順の記号にする
function normalizer() {
  const ids = new Map();
  return (text) => text
    .replace(/\b[0-9A-HJKMNP-TV-Z]{26}\b/g, (id) => {
      if (!ids.has(id)) ids.set(id, `<id${ids.size + 1}>`);
      return ids.get(id);
    })
    .replace(/\d{4}-\d\d-\d\d[T ]\d\d:\d\d:\d\d(\.\d+)?(Z|[+-]\d\d(:\d\d)?)/g, '<ts>');
}

async function runMode(mode, pg, work) {
  const url = await pg.createDatabase(`pf_w_${mode}`);
  migrate(url);
  const nodePort = await freePort();
  const nativePort = await freePort();
  const common = {
    PRAEFORMA_LOCAL_MODE: '1',
    PRAEFORMA_LOCAL_STORAGE: 'postgres',
    PRAEFORMA_DATABASE_URL: url,
    PRAEFORMA_PUBLIC_URL: PUBLIC_URL,
    PRAEFORMA_GIT_REPOS_ROOT: join(work, 'no-repos'),
    EXCUBITOR_SERVICE_VERSION: '',
    PRAEFORMA_SERVICE_VERSION: '',
    npm_package_version: '',
  };
  const children = [];
  try {
    const nodeEnv = { ...common, PRAEFORMA_PORT: String(nodePort) };
    if (mode === 'fwd') nodeEnv.PRAEFORMA_NATIVE_URL = `http://127.0.0.1:${nativePort}`;
    if (mode !== 'node') {
      const native = start(`native(${mode})`, resolve(values.native), [], { ...common, PRAEFORMA_PORT: String(nativePort), PRAEFORMA_REPO_ROOT: repoRoot });
      children.push(native);
      await waitHealthy(nativePort, native, `native(${mode})`);
    }
    const node = start(`node(${mode})`, process.execPath, ['--import', 'tsx', 'server/src/local.ts'], nodeEnv);
    children.push(node);
    await waitHealthy(nodePort, node, `node(${mode})`);
    const target = mode === 'native' ? nativePort : nodePort;
    const normalize = normalizer();

    // 下ごしらえ (どの構成でも Node 版の API で作る。プロジェクトの作成はまだ移していない)
    const seed = async (method, path, body) => {
      const res = await send(nodePort, method, path, JSON_HEADERS, JSON.stringify(body));
      if (res.status >= 300) throw new Error(`seed ${method} ${path} -> ${res.status} ${res.body}`);
      normalize(res.body); // id の記号を構成どうしで揃える
      return JSON.parse(res.body);
    };
    const project = (await seed('POST', '/api/projects', { name: 'Writes', org_id: 'org-w' })).project;
    const other = (await seed('POST', '/api/projects', { name: 'Elsewhere', org_id: 'org-w' })).project;
    const ctx = { P: `/api/projects/${project.id}` };
    ctx.otherDomain = (await seed('POST', `/api/projects/${other.id}/domains`, { name: 'Foreign' })).domain.id;
    ctx.otherObject = (await seed('POST', `/api/projects/${other.id}/objects`, { domain_id: ctx.otherDomain, label: 'Foreign thing' })).object.id;

    const transcript = [];
    for (const step of steps) {
      const body = step.raw !== undefined ? step.raw
        : step.body === undefined ? undefined
        : JSON.stringify(typeof step.body === 'function' ? step.body(ctx) : step.body);
      const res = await send(target, step.method, step.path(ctx), step.headers ?? JSON_HEADERS, body);
      if (step.save && res.status < 300) ctx[step.save] = Object.values(JSON.parse(res.body))[0].id;
      transcript.push(`${step.label}: ${res.status} ${res.headers['content-type'] ?? '-'} ${normalize(res.body)}`);
    }

    // 最後の DB の行 (audit_log は書いた順、domains は project と名前の順)
    const { Client } = serverRequire('pg');
    const db = new Client({ connectionString: url });
    await db.connect();
    const dump = async (sql) => (await db.query(sql)).rows.map((r) => normalize(JSON.stringify(r.row)));
    transcript.push('-- domains', ...await dump(`SELECT row_to_json(d) AS row FROM domains d JOIN projects p ON p.id = d.project_id ORDER BY p.name, d.name`));
    transcript.push('-- objects', ...await dump(`SELECT row_to_json(o) AS row FROM objects o JOIN projects p ON p.id = o.project_id ORDER BY p.name, o.label`));
    transcript.push('-- object_attrs', ...await dump(`SELECT row_to_json(a) AS row FROM (SELECT * FROM object_attrs ORDER BY id) a`));
    transcript.push('-- audit_log', ...await dump(`SELECT row_to_json(a) AS row FROM (SELECT * FROM audit_log ORDER BY id) a`));
    await db.end();
    if (mode === 'fwd' && !node.log().includes('native forward')) transcript.push('!! fwd did not enable the native forward');
    return transcript;
  } catch (e) {
    for (const c of children) console.error(`--- ${c.label} log ---\n${c.log()}`);
    throw e;
  } finally {
    for (const c of children) c.kill('SIGTERM');
    await new Promise((r) => setTimeout(r, 300));
  }
}

const work = mkdtempSync(join(tmpdir(), 'pf-write-parity-'));
let pg = null;
let failures = 0;
try {
  pg = await startPostgres(join(work, 'pg'), values['pg-bindir']);
  const results = {};
  for (const mode of ['node', 'native', 'fwd']) results[mode] = await runMode(mode, pg, work);
  const base = results.node;
  for (const mode of ['native', 'fwd']) {
    const other = results[mode];
    const n = Math.max(base.length, other.length);
    let diffs = 0;
    for (let i = 0; i < n; i++) {
      if (base[i] === other[i]) continue;
      diffs += 1;
      console.log(`FAIL ${mode} line ${i + 1}\n  node:  ${base[i]}\n  ${mode}: ${other[i]}`);
    }
    if (diffs === 0) console.log(`${n}/${n} matched (${mode} writes)`);
    failures += diffs;
  }
  if (process.env.PF_WRITE_PARITY_SHOW) console.log(base.join('\n'));
} catch (e) {
  failures += 1;
  console.error(String(e?.stack ?? e));
} finally {
  try { pg?.stop(); } catch (e) { console.error(`pg_ctl stop failed: ${e}`); }
  rmSync(work, { recursive: true, force: true });
}
process.exit(failures === 0 ? 0 : 1);
