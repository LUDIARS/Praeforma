// /ws/edit の入力の扱い (ws/collab.ts)。応答は C++ 版と同じ。DB と本物の Cernere は使わない
import assert from 'node:assert/strict';
import { generateKeyPairSync } from 'node:crypto';
import { createServer, type Server } from 'node:http';
import { connect, type AddressInfo } from 'node:net';
import { after, afterEach, before, test } from 'node:test';
import { V4 } from 'paseto';
import { WebSocket } from 'ws';
import { startPaseto, verifyPaseto } from '../../auth/paseto.ts';
import { attachCollab } from '../../ws/collab.ts';

const AUDIENCE = 'https://pf.example.test';
const { publicKey, privateKey } = generateKeyPairSync('ed25519');
const servers: Server[] = [];
// 受け止められなかった例外。どのテストでも空のまま
const uncaught: unknown[] = [];
let port = 0;
let token = '';

async function listen(server: Server): Promise<number> {
  servers.push(server);
  await new Promise<void>((ok) => server.listen(0, '127.0.0.1', ok));
  return (server.address() as AddressInfo).port;
}

before(async () => {
  process.on('uncaughtException', (e) => uncaught.push(e));
  process.on('unhandledRejection', (e) => uncaught.push(e));
  const raw = publicKey.export({ format: 'der', type: 'spki' }).subarray(-32).toString('base64');
  const keys = await listen(createServer((_req, res) => res.end(JSON.stringify({ keys: [{ kid: 'k', public_key: raw }] }))));
  startPaseto({ cernereBaseUrl: `http://127.0.0.1:${keys}`, audience: AUDIENCE });
  token = await V4.sign({ kind: 'user_for_project', sub: 'u' }, privateKey, { audience: AUDIENCE, expiresIn: '10m' });
  for (let i = 0; i < 200 && !(await verifyPaseto(token)); i += 1) await new Promise((ok) => setTimeout(ok, 10));
  const server = createServer((_req, res) => res.end('ok'));
  // DB の代わりに、 利用者が居る project を決めておく
  attachCollab(server, async (projectId) => {
    if (projectId === 'down') throw new Error('db_unavailable');
    return ({ p: 'owner', read: 'viewer' } as const)[projectId];
  });
  port = await listen(server);
});

afterEach(async () => {
  await new Promise((ok) => setTimeout(ok, 20));
  assert.deepEqual(uncaught.splice(0), []);
});

after(() => {
  for (const server of servers) {
    server.closeAllConnections();
    server.close();
  }
});

/** つないで、届いたメッセージを順に読めるようにする。 */
async function open(project = 'p') {
  const ws = new WebSocket(`ws://127.0.0.1:${port}/ws/edit?project=${project}`);
  const received: Array<Record<string, unknown>> = [];
  let wake = () => {};
  const closed = new Promise<number>((ok) => ws.on('close', ok));
  ws.on('message', (data) => { received.push(JSON.parse(data.toString())); wake(); });
  ws.on('error', () => {});
  await new Promise((ok) => ws.on('open', ok));
  const next = async () => {
    while (received.length === 0) await new Promise<void>((ok) => { wake = ok; });
    return received.shift()!;
  };
  return { ws, next, closed };
}

async function join(project = 'p') {
  const peer = await open(project);
  peer.ws.send(JSON.stringify({ type: 'auth', token }));
  assert.equal((await peer.next()).type, 'hello');
  assert.equal((await peer.next()).type, 'presence');
  return peer;
}

const frame = (first: number, payload: number[]) => Buffer.from([first, 0x80 | payload.length, 0, 0, 0, 0, ...payload]);
const nested = (type: string, depth: number) => `{"type":"${type}","op":"o","target_kind":"k","target_id":"t","payload":${'['.repeat(depth)}${']'.repeat(depth)}}`;

test('規約に合わないフレームは番号を付けて閉じる', { timeout: 10_000 }, async () => {
  for (const [bytes, code] of [[frame(0x83, [0x78]), 1002], [frame(0x81, [0xff]), 1007],
    [Buffer.from([0x81, 0xff, 0, 0, 0, 0, 0x06, 0x40, 0, 1, 0, 0, 0, 0]), 1009]] as const) {
    const { ws, closed } = await open();
    (ws as unknown as { _socket: { write(data: Buffer): void } })._socket.write(bytes);
    assert.equal(await closed, code);
  }
});

test('形の合わない値は、認証の前も後も接続を保つ', { timeout: 10_000 }, async () => {
  const early = await open();
  early.ws.send('null');
  early.ws.send('{');
  assert.equal((await early.next()).code, 'bad_json');
  early.ws.terminate();
  await early.closed;

  const peer = await join();
  for (const value of ['null', '5', '[]', '{}']) peer.ws.send(value);
  peer.ws.send('{"type":"cursor","payload":1}');
  assert.equal((await peer.next()).type, 'presence');
  peer.ws.terminate();
  await peer.closed;
});

test('メンバーでない人は受けず、 編集の役割でない人の op を断る', { timeout: 10_000 }, async () => {
  for (const [project, code, closeCode] of [['other', 'forbidden', 4003], ['down', 'db_unavailable', 4013]] as const) {
    const peer = await open(project);
    peer.ws.send(JSON.stringify({ type: 'auth', token }));
    assert.equal((await peer.next()).code, code);
    assert.equal(await peer.closed, closeCode);
  }
  const viewer = await join('read');
  viewer.ws.send(JSON.stringify({ type: 'op', op: 'o', target_kind: 'k', target_id: 't' }));
  assert.equal((await viewer.next()).code, 'forbidden');
  viewer.ws.terminate();
  await viewer.closed;
});

test('入れ子は 1000 段までで、深すぎるものは bad_json', { timeout: 10_000 }, async () => {
  const peer = await join();
  peer.ws.send(nested('cursor', 1000));
  assert.equal((await peer.next()).type, 'presence');
  for (const text of [nested('cursor', 1001), nested('cursor', 100_000), nested('op', 100_000)]) {
    peer.ws.send(text);
    assert.equal((await peer.next()).code, 'bad_json');
  }
  peer.ws.terminate();
  await peer.closed;
});

test('ほかのパスへの切り替えの要求には 404 を返して閉じる', { timeout: 10_000 }, async () => {
  const upgrade = (onConnect: (socket: ReturnType<typeof connect>) => void) => new Promise<string>((ok) => {
    let text = '';
    const socket = connect(port, '127.0.0.1', () => {
      socket.write('GET /other HTTP/1.1\r\nHost: x\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n\r\n');
      onConnect(socket);
    });
    socket.on('data', (data) => { text += data; });
    socket.on('error', () => {});
    socket.on('close', () => ok(text));
  });
  assert.match(await upgrade(() => {}), /^HTTP\/1\.1 404 Not Found\r\n/);
  await upgrade((socket) => setImmediate(() => socket.resetAndDestroy()));
  await (await join()).ws.terminate();
});
