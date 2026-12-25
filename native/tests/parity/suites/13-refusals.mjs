// 断り方と死活確認: 本文の上限は 413、整数でないページの指定と DB が受けない値は 400、重なりは 409。
// 死活確認の db は、動いている間に DB が止まれば down、戻れば connected になる (サーバと DB の間に、止められる中継を置く)。
import assert from 'node:assert/strict';
import { connect, createServer } from 'node:net';
import { send } from '../lib.mjs';

async function refusals(kit) {
  const { project } = await kit.seed('POST', '/api/projects', { name: '断り方', org_id: 'org' });
  const P = `/api/projects/${project.id}`;
  const { domain } = await kit.seed('POST', `${P}/domains`, { name: 'Core' });
  const { layout } = await kit.seed('POST', `${P}/layouts`, { name: 'Scene' });
  const ask = (label, method, path, status, body) => kit.request(label, { method, path: P + path, status, ...(typeof body === 'string' ? { raw: body } : { body }) });

  for (const query of ['limit=1.5', 'limit=0', 'limit=-1', 'limit=Infinity', 'limit=1e30', 'offset=0.5', 'offset=1e30', 'offset=9007199254740993'])
    await ask(query, 'GET', `/objects?${query}`, 400);
  for (const query of ['limit=2.0', 'limit=1000', 'offset=1e2', 'offset=9007199254740991']) await ask(query, 'GET', `/objects?${query}`, 200);

  const positions = JSON.stringify({ positions: [{ layoutId: layout.id, x: 0, y: 0 }] });
  await ask('body at the limit', 'PUT', '/scene-map/positions', 200, positions.padEnd(65536, ' '));
  await ask('body over the limit by 1', 'PUT', '/scene-map/positions', 413, positions.padEnd(65537, ' '));

  // 受け入れの結果がある条件は、差し替えられない
  const target = [{ kind: 'domain', ref_id: domain.id }];
  const { spec } = await kit.seed('POST', `${P}/specs`, { code: 'S-1', title: 's', targets: target, acceptance: [{ text: '条件' }] });
  const { rows: [condition] } = await kit.db.query('SELECT id FROM spec_acceptance WHERE spec_id = $1', [spec.id]);
  const { run } = await kit.seed('POST', `${P}/acceptance/runs`, { layout_id: layout.id, platform: 'web' });
  await kit.seed('POST', `${P}/acceptance/runs/${run.id}/results`, { results: [{ acceptance_id: condition.id, status: 'pass' }] });
  await ask('replace acceptance with results', 'PUT', `/specs/${spec.id}/acceptance`, 409, { items: [{ text: '新' }] });

  // 同じ code と名前を同時に送る。片方だけが残り、もう片方は 409
  for (const [label, path, body] of [['code', '/specs', { code: 'S-2', title: 's', targets: target }], ['name', '/domains', { name: '同時' }]]) {
    const answers = await Promise.all(Array.from({ length: 6 }, () => send(kit.targetPort, 'POST', P + path, kit.defaultHeaders, JSON.stringify(body))));
    kit.record(`same ${label} at once`, answers.map((res) => res.status).sort());
  }
}

/** 止めたり戻したりできる、DB への中継 */
async function relay(databaseUrl) {
  const target = new URL(databaseUrl);
  const sockets = new Set();
  let open = true;
  const server = createServer((near) => {
    if (!open) return near.destroy();
    const far = connect(Number(target.port), target.hostname);
    for (const [a, b] of [[near, far], [far, near]]) {
      sockets.add(a);
      a.on('error', () => {}).on('close', () => { sockets.delete(a); b.destroy(); });
      a.pipe(b);
    }
  });
  await new Promise((ok) => server.listen(0, '127.0.0.1', ok));
  const url = new URL(databaseUrl);
  url.port = String(server.address().port);
  const stop = () => { open = false; for (const socket of sockets) socket.destroy(); };
  return { url: url.href, stop, start: () => { open = true; }, close: () => { stop(); server.close(); } };
}

async function health(kit) {
  const { stop, start } = kit.setup;
  const read = async () => {
    const started = Date.now();
    const res = await send(kit.targetPort, 'GET', '/api/health', {});
    assert.ok(Date.now() - started < 1000, 'health waited for the database');
    return { status: res.status, ...JSON.parse(res.body) };
  };
  const record = async (label) => { const { status, ok, db } = await read(); kit.record(label, { status, ok, db }); };
  await record('while the database runs');
  stop();
  await kit.until('db is down', async () => (await read()).db === 'down', 15_000);
  await record('after the database stopped');
  start();
  await kit.until('db is back', async () => (await read()).db === 'connected', 15_000);
  await record('after the database came back');
  await kit.request('requests work again', { method: 'GET', path: '/api/projects', status: 200 });
}

export default [
  { name: '13-refusals', run: refusals },
  {
    name: '13-health',
    async setup({ databaseUrl }) {
      const proxy = await relay(databaseUrl);
      return { ...proxy, env: { PRAEFORMA_DATABASE_URL: proxy.url }, cleanup: proxy.close };
    },
    run: health,
  },
];
