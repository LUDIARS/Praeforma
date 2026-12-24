// WebSocket /ws/edit (server/src/ws/collab.ts)。複数人モードの Node 版と C++ に同じ筋書きを流し、
// 各参加者が受けたメッセージを順に、最後に edit_sessions・edit_ops を比べる。
// 30 秒の ping・応答しない相手の切断・続けて送ったときの順番は ctest (tests/areas/02_collab_tests.cpp)。
import assert from 'node:assert/strict';
import { createHash, randomBytes } from 'node:crypto';
import { request } from 'node:http';
import { serverRequire } from '../lib.mjs';

const { WebSocket } = serverRequire('ws');
const LONG = 2000;

/** 長いメッセージは、記録が読めるように長さとハッシュにする (id と時刻は記号にしてから)。 */
const brief = (kit, text) => {
  const plain = kit.normalize(text);
  return plain.length <= LONG ? plain : `${plain.slice(0, 80)}… ${plain.length} chars ${createHash('sha256').update(plain).digest('hex')}`;
};

class Peer {
  constructor(kit, name, query) {
    Object.assign(this, { kit, name, received: [], read: 0, close: null, failed: null });
    this.ws = new WebSocket(`ws://127.0.0.1:${kit.targetPort}/ws/edit${query}`);
    this.ws.on('upgrade', (res) => {
      const { upgrade, connection, 'sec-websocket-extensions': extensions } = res.headers;
      this.handshake = { status: res.statusCode, upgrade, connection, extensions };
    });
    this.ws.on('message', (data, binary) => this.received.push(`${binary ? 'binary ' : ''}${data}`));
    this.ws.on('close', (code, reason) => { this.close = { code, reason: reason.toString() }; });
    this.ws.on('error', (e) => { this.failed = e; });
  }

  static async open(kit, name, project) {
    const peer = new Peer(kit, name, `?project=${project}`);
    await kit.until(`${name} opens`, () => peer.handshake && peer.ws.readyState === WebSocket.OPEN);
    return peer;
  }

  send(value) { this.ws.send(typeof value === 'string' || Buffer.isBuffer(value) ? value : JSON.stringify(value)); }

  /** 次の count 通を待ち、型の並びを確かめて記録する。 */
  async expect(label, types) {
    await this.kit.until(`${label}: ${this.name} receives ${types.join(',')}`, () => this.received.length >= this.read + types.length);
    const messages = this.received.slice(this.read, this.read + types.length);
    this.read += types.length;
    this.kit.count += messages.length;
    assert.deepEqual(messages.map((text) => JSON.parse(text).type), types, `${label} (${this.kit.mode}): ${this.name}`);
    for (const text of messages) this.kit.record(`${label} -> ${this.name}`, brief(this.kit, text));
    return messages.map((text) => JSON.parse(text));
  }

  async expectClose(label, code) {
    await this.kit.until(`${label}: ${this.name} is closed`, () => this.close);
    assert.equal(this.close.code, code, `${label} (${this.kit.mode})`);
    this.kit.record(`${label} -> ${this.name} closed`, this.close);
  }

  async leave() {
    this.ws.close();
    await this.kit.until(`${this.name} leaves`, () => this.close);
  }
}

/** 切り替えの要求を生で送り、返った status を読む (応答なしで切られたら null)。 */
function handshake(kit, path, headers) {
  return new Promise((ok) => {
    const req = request({ host: '127.0.0.1', port: kit.targetPort, path, agent: false, headers: { connection: 'Upgrade', upgrade: 'websocket',
      'sec-websocket-version': '13', 'sec-websocket-key': randomBytes(16).toString('base64'), ...headers } });
    req.on('upgrade', (res, socket) => { socket.destroy(); ok(res.statusCode); });
    req.on('response', (res) => { res.resume(); ok(res.statusCode); });
    req.on('error', () => ok(null));
    req.end();
  });
}

async function run(kit) {
  kit.seedHeaders = { authorization: `Bearer ${await kit.cernere.token('user-owner', { displayName: 'オーナー' })}` };
  const project = (await kit.seed('POST', '/api/projects', { name: 'Collab', org_id: 'org' })).project.id;
  const elsewhere = (await kit.seed('POST', '/api/projects', { name: 'Elsewhere', org_id: 'org' })).project.id;
  for (const [user_id, role] of [['user-member', 'planner'], ['user-viewer', 'viewer'], ['user-reviewer', 'reviewer']])
    await kit.seed('POST', `/api/projects/${project}/members`, { user_id, role });
  const ownerToken = await kit.cernere.token('user-owner', { displayName: 'オーナー "A"\n' });
  const memberToken = await kit.cernere.token('user-member');

  // 受けない接続。project が無いとき、Node 版は応答せずに切り、C++ は 403 (どちらもつながらない)
  for (const path of ['/ws/edit', '/ws/edit?project=', '/ws/edit?other=1']) {
    const status = await handshake(kit, path);
    assert.ok(status === null || status === 403, `${path}: ${status}`);
    kit.record(`refused ${path}`, 'not connected');
  }
  for (const [label, headers] of [['bad key', { 'sec-websocket-key': 'short' }], ['bad version', { 'sec-websocket-version': '7' }]]) {
    const status = await handshake(kit, `/ws/edit?project=${project}`, headers);
    assert.equal(status, 400, label);
    kit.record(`refused ${label}`, String(status));
  }

  // 認証前
  const early = await Peer.open(kit, 'early', project);
  kit.record('handshake', early.handshake);
  for (const text of ['', '{', '{"type":"auth"', '\ufeff{}', Buffer.from([0xff, 0xfe])]) {
    early.send(text);
    await early.expect(`before auth ${JSON.stringify(String(text))}`, ['error']);
  }
  early.send({ type: 'op', op: 'x', target_kind: 'k', target_id: 't' });
  await early.expect('op before auth', ['error']);
  await early.expectClose('op before auth', 4001);
  const badTokens = [undefined, null, 5, ['x']].map((token) => [`token ${JSON.stringify(token)}`, { type: 'auth', token }, 4001]);
  for (const [label, message, code] of [
    ['number', 5, 4001], ['string', '"auth"', 4001], ['array', [], 4001], ['pong', { type: 'pong' }, 4001], ['type case', { type: 'AUTH', token: ownerToken }, 4001],
    ...badTokens,
    ['empty token', { type: 'auth', token: '' }, 4002],
    ['garbage', { type: 'auth', token: 'v4.public.AAAA' }, 4002],
    ['unknown key', { type: 'auth', token: await kit.cernere.foreignToken('user-owner') }, 4002],
    ['expired', { type: 'auth', token: await kit.cernere.token('user-owner', { exp: '2020-01-01T00:00:00.000Z' }, { expiresIn: undefined }) }, 4002],
    ['other audience', { type: 'auth', token: await kit.cernere.token('user-owner', {}, { audience: 'https://other.example.test' }) }, 4002],
    ['service token', { type: 'auth', token: await kit.cernere.token('user-owner', { kind: 'service' }) }, 4002],
  ]) {
    const peer = await Peer.open(kit, 'refused', project);
    peer.send(message);
    await peer.expect(`auth ${label}`, ['error']);
    await peer.expectClose(`auth ${label}`, code);
  }

  // project のメンバーでなければ受けない。無い project も同じ
  for (const [label, target, token] of [['not a member', project, await kit.cernere.token('user-outsider')], ['member of another project', elsewhere, memberToken], ['missing project', 'none', ownerToken]]) {
    const peer = await Peer.open(kit, 'refused', target);
    peer.send({ type: 'auth', token });
    await peer.expect(label, ['error']);
    await peer.expectClose(label, 4003);
  }

  // 規約に合わないフレーム (マスクは 0)。番号を付けて閉じる
  const frame = (first, payload) => Buffer.concat([Buffer.from([first, 0x80 | payload.length, 0, 0, 0, 0]), Buffer.from(payload)]);
  for (const [label, bytes, code] of [
    ['reserved opcode', frame(0x83, 'x'), 1002], ['reserved bits', frame(0xf1, 'x'), 1002], ['text not in UTF-8', frame(0x81, [0xff]), 1007],
    ['too large', Buffer.from([0x81, 0xff, 0, 0, 0, 0, 0x06, 0x40, 0, 1, 0, 0, 0, 0]), 1009],	// 100 MiB + 1
  ]) {
    const peer = await Peer.open(kit, 'malformed', project);
    peer.ws._socket.write(bytes);
    await peer.expectClose(`frame ${label}`, code);
  }
  // 形の合わない値と深い入れ子。何も返らないものは、次の応答が最初に届くことで確かめる
  const nested = (depth) => `{"type":"cursor","payload":${'['.repeat(depth)}${']'.repeat(depth)}}`;
  const odd = await Peer.open(kit, 'odd', project);
  odd.send('null');
  odd.send(nested(1001));
  await odd.expect('odd values before auth', ['error']);
  await odd.leave();

  // 参加。同じ人の 2 つ目の接続と、別の project の人
  const a = await Peer.open(kit, 'a', project);
  a.send({ type: 'auth', token: ownerToken });
  await a.expect('a joins', ['hello', 'presence']);
  const b = await Peer.open(kit, 'b', `${project}&project=ignored`);
  b.send(Buffer.from(JSON.stringify({ type: 'auth', token: memberToken })));	// バイナリのフレームも読む
  await b.expect('b joins', ['hello', 'presence']);
  await a.expect('b joins', ['presence']);
  const c = await Peer.open(kit, 'c', elsewhere);
  c.send({ type: 'auth', token: ownerToken });
  await c.expect('c joins elsewhere', ['hello', 'presence']);
  const a2 = await Peer.open(kit, 'a2', encodeURIComponent(project));
  a2.send({ type: 'auth', token: ownerToken });
  await a2.expect('a2 joins', ['hello', 'presence']);
  for (const peer of [a, b]) await peer.expect('a2 joins', ['presence']);

  // cursor。値の形は問わず、無い・null は null
  const cursors = [{ x: 1.5, 2: 'b', 1: 'a', 名: '前\u2028' }, 0, false, '', [], '{"type":"cursor","payload":1e400}', null, '{"type":"cursor"}',
    '{"type":"cursor","payload":{"a":1,"a":-0,"s":"\\ud800"}}'];
  for (const cursor of cursors) {
    b.send(typeof cursor === 'string' && cursor ? cursor : { type: 'cursor', payload: cursor });
    for (const peer of [a, b, a2]) await peer.expect(`cursor ${JSON.stringify(cursor)}`, ['presence']);
  }

  // 応答の無いもの。次の op の配送が最初に届くことで、何も返らないことを確かめる
  for (const message of [{ type: 'pong', ts: 1 }, { type: 'auth', token: 'again' }, { type: 'nope' }, {}, 5, [], { type: 7 }, null]) a.send(message);

  // 入れ子は 1000 段まで
  for (const text of [nested(1000), nested(1)]) {
    b.send(text);
    for (const peer of [a, b, a2]) await peer.expect(`nested ${text.length}`, ['presence']);
  }
  for (const text of [nested(1001), nested(100_000), nested(100_000).replace('"cursor"', '"op","op":"o","target_kind":"k","target_id":"t"')]) {
    b.send(text);
    await b.expect(`nested ${text.length}`, ['error']);
  }

  // op。送った接続には返らず、同じ人の別の接続には届く
  const op = async (label, message) => {
    a.send(message);
    for (const peer of [b, a2]) await peer.expect(`op ${label}`, ['op']);
  };
  const base = { type: 'op', op: 'update', target_kind: 'spec', target_id: 'S-1' };
  await op('full', { ...base, payload: { title: '題', n: 1e21, nested: { z: 1, 0: 2 } }, prev_version: 3 });
  await op('no payload', base);
  await op('null payload', { ...base, payload: null, prev_version: null });
  await op('scalar payload', { ...base, payload: 'text', prev_version: '3' });
  await op('false payload', { ...base, payload: false, prev_version: 0 });
  await op('infinite payload', '{"type":"op","op":"o","target_kind":"k","target_id":"t","payload":1e400}');
  await op('extra fields', { ...base, id: 9, user_id: 'someone', created_at: 'then', payload: [1] });
  await op('large payload', { ...base, payload: { text: 'あ"\\\n'.repeat(400_000) } });	// 1 MiB を超える
  await op('lone surrogate in op', '{"type":"op","op":"o\\ud800","target_kind":"k","target_id":"t"}');
  // DB が拒む値。配送は続き、id と created_at は null
  await op('fractional prev_version', { ...base, prev_version: 1.5 });
  await op('infinite prev_version', '{"type":"op","op":"o","target_kind":"k","target_id":"t","prev_version":1e400}');
  await op('NUL in target_id', { ...base, target_id: 'a\0b' });
  await op('NUL in payload', { ...base, payload: { a: '\0' } });
  await op('lone surrogate in payload', '{"type":"op","op":"o","target_kind":"k","target_id":"t","payload":"\\udc00"}');

  // 項目の足りない op は、送った人だけに返る
  for (const broken of [{ op: undefined }, { op: '' }, { target_kind: 1 }, { target_kind: '' }, { target_id: null }, { target_id: '' }]) {
    a.send({ ...base, ...broken });
    await a.expect(`bad op ${JSON.stringify(broken)}`, ['error']);
  }
  a.send('not json');
  await a.expect('bad json after auth', ['error']);
  c.send({ ...base, target_id: 'elsewhere' });	// 1 人だけの project。誰にも届かず、記録だけ残る

  // 読むだけの役割。参加とカーソルはでき、op は送った人だけに断りが返る
  for (const role of ['viewer', 'reviewer']) {
    const reader = await Peer.open(kit, role, project);
    reader.send({ type: 'auth', token: await kit.cernere.token(`user-${role}`) });
    await reader.expect(`${role} joins`, ['hello', 'presence']);
    for (const peer of [a, b, a2]) await peer.expect(`${role} joins`, ['presence']);
    reader.send({ type: 'cursor', payload: { x: 1 } });
    for (const peer of [a, b, a2, reader]) await peer.expect(`${role} moves`, ['presence']);
    reader.send({ ...base, target_id: role });
    await reader.expect(`${role} op`, ['error']);
    await op(`${role} still receives`, base);
    await reader.expect(`${role} still receives`, ['op']);
    await reader.leave();
    for (const peer of [a, b, a2]) await peer.expect(`${role} leaves`, ['presence']);
  }

  // 退出。順は参加した順のまま
  await a.leave();
  for (const peer of [b, a2]) await peer.expect('a leaves', ['presence']);
  b.ws.terminate();
  await a2.expect('b drops', ['presence']);
  const back = await Peer.open(kit, 'a3', project);
  back.send({ type: 'auth', token: memberToken });
  await back.expect('a3 joins', ['hello', 'presence']);
  await a2.expect('a3 joins', ['presence']);

  await kit.until('the op elsewhere is stored', async () => (await kit.db.query("SELECT 1 FROM edit_ops WHERE target_id = 'elsewhere'")).rowCount);
  for (const peer of [a2, c]) await peer.leave();
  await back.expect('a2 leaves', ['presence']);
  await kit.until('disconnects are stored', async () => (await kit.db.query('SELECT 1 FROM edit_sessions WHERE disconnected_at IS NOT NULL')).rowCount === 6);
  for (const peer of [a, b, c, a2, back]) assert.equal(peer.received.length, peer.read, `${peer.name} (${kit.mode}) received more: ${peer.received.slice(peer.read)}`);

  // 参加している間は disconnected_at が無い
  await kit.dump('edit_sessions', 'SELECT * FROM edit_sessions ORDER BY connected_at');
  await kit.dump('edit_ops', "SELECT id, project_id, session_id, user_id, op, target_kind, target_id, left(payload::text, 200) AS payload, md5(payload::text) AS payload_md5, prev_version, created_at FROM edit_ops ORDER BY id");
  await kit.dump('audit', 'SELECT * FROM audit_log ORDER BY id');
  await back.leave();

  // ほかのパスへの切り替えの要求には、普通の 404 で答える
  for (const path of ['/ws', '/other']) {
    const status = await handshake(kit, path);
    assert.equal(status, 404, path);
    kit.record(`upgrade ${path}`, String(status));
  }
  // 普通の GET は WebSocket ではなく HTTP として答える
  await kit.request('plain GET', { method: 'GET', path: `/ws/edit?project=${project}`, status: 404 });
}

export default { name: '02-collab', multiUser: true, run };
