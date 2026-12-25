// 一覧: 51 件目からもページをたどって全部読めること、同じ並びの値が続いても抜けと重なりが無いこと、
// ビジュアルの一覧が画像の中身を DB から読まないこと。
import assert from 'node:assert/strict';
import { connect, createServer } from 'node:net';

const COUNT = 60;

async function pages(kit) {
  const { project } = await kit.seed('POST', '/api/projects', { name: '一覧', org_id: 'org' });
  const P = `/api/projects/${project.id}`;
  const { domain } = await kit.seed('POST', `${P}/domains`, { name: 'Core' });
  const id = (prefix, i) => `${prefix}${String((i * 7) % COUNT).padStart(3, '0')}`; // 入れた順と番号の順を変える
  for (let i = 0; i < COUNT; i += 1) {
    await kit.db.query("INSERT INTO objects (id, project_id, domain_id, label) VALUES ($1, $2, $3, '同じ名前')", [id('o', i), project.id, domain.id]);
    await kit.db.query("INSERT INTO specs (id, project_id, code, title, updated_at, status, created_by) VALUES ($1, $2, $3, 't', '2026-01-01T00:00:00Z', $4, 'u')",
      [id('s', i), project.id, `C-${i}`, i < 5 ? 'approved' : 'draft']);
    await kit.db.query("INSERT INTO object_feedback (id, project_id, title, created_by, created_at) VALUES ($1, $2, 't', 'u', '2026-01-01T00:00:00Z')", [id('f', i), project.id]);
  }
  for (const path of ['/objects', '/specs', '/feedback']) {
    const seen = [];
    for (let offset = 0; offset < COUNT; offset += 20) {
      const res = await kit.request(`${path} from ${offset}`, { method: 'GET', path: `${P}${path}?limit=20&offset=${offset}`, status: 200 });
      const page = JSON.parse(res.body);
      assert.equal(page.total, COUNT);
      seen.push(...page.items.map((item) => item.id));
    }
    assert.equal(new Set(seen).size, COUNT, `${path} skipped or repeated a row`);
  }
  // total は絞り込んだ後の件数
  for (const [path, total] of [['/specs?status=approved', 5], [`/objects?domain=${domain.id}`, COUNT], ['/objects?domain=none', 0], ['/feedback?state=resolved', 0]]) {
    const res = await kit.request(path.replace(domain.id, '<domain>'), { method: 'GET', path: P + path, status: 200 });
    assert.equal(JSON.parse(res.body).total, total, path);
  }
}

/** DB から届いたバイト数を数える中継 */
async function meter(databaseUrl) {
  const target = new URL(databaseUrl);
  let bytes = 0;
  const sockets = new Set();
  const server = createServer((near) => {
    const far = connect(Number(target.port), target.hostname);
    far.on('data', (chunk) => { bytes += chunk.length; });
    for (const [a, b] of [[near, far], [far, near]]) {
      sockets.add(a);
      a.on('error', () => {}).on('close', () => { sockets.delete(a); b.destroy(); });
      a.pipe(b);
    }
  });
  await new Promise((ok) => server.listen(0, '127.0.0.1', ok));
  const url = new URL(databaseUrl);
  url.port = String(server.address().port);
  return { url: url.href, bytes: () => bytes, close: () => { for (const socket of sockets) socket.destroy(); server.close(); } };
}

async function visuals(kit) {
  const { proxy } = kit.setup;
  const { project } = await kit.seed('POST', '/api/projects', { name: '画像', org_id: 'org' });
  const size = 1024 * 1024;
  for (let i = 0; i < 30; i += 1) {
    await kit.db.query(`INSERT INTO project_visuals (id, project_id, kind, label, note, featured, mime_type, byte_size, digest, data_url, revision, created_by, created_at, updated_at)
      VALUES ($1, $2, 'screenshot', $1, '', false, 'image/png', $3, $1, repeat('a', $3), 1, 'u', '2026-01-01T00:00:00Z', '2026-01-01T00:00:00Z')`, [`v${String(i).padStart(2, '0')}`, project.id, size]);
  }
  const before = proxy.bytes();
  const res = await kit.request('30 visuals', { method: 'GET', path: `/api/projects/${project.id}/visuals`, status: 200 });
  const read = proxy.bytes() - before;
  assert.equal(JSON.parse(res.body).items.length, 30);
  assert.ok(read < 100_000, `the list read ${read} bytes from the database`);
}

export default [
  { name: '14-lists', run: pages },
  {
    name: '14-visuals',
    async setup({ databaseUrl }) {
      const proxy = await meter(databaseUrl);
      return { proxy, env: { PRAEFORMA_DATABASE_URL: proxy.url }, cleanup: proxy.close };
    },
    run: visuals,
  },
];
