// Notion 同期 (/notion-sync の 4 本と定期同期)。相手はこのファイルの代役だけで、本物の Notion には繋がない:
// https://api.notion.com への要求を originMap で代役へ向ける。代役が受けた要求の順番と本文、書いた表も比べる。
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { fakeUpstream, replyJson } from '../kit.mjs';

const TOKEN = 'mock-notion-token';
const TEAM = '開発';
const uuid = (n) => `00000000-0000-4000-8000-${String(n).padStart(12, '0')}`;
const board = (n) => `12345678-1234-4000-8000-${String(n).padStart(12, '0')}`;
const text = (content) => ({ type: 'text', text: { content } });
const plain = (content) => ({ type: 'text', plain_text: content, text: { content: `別の値 ${content}` } });
const paragraph = (content, extra = {}) => ({ type: 'paragraph', paragraph: { rich_text: [text(content)] }, ...extra });

/** ページ・ブロック・コメントを持つ Notion の代役。faults に入れたものは、当たった最初の要求で 1 回だけ使う。 */
async function fakeNotion() {
  const pages = new Map();
  const blocks = new Map();
  const comments = new Map();
  const faults = [];
  const state = { delayMs: 0, inFlight: 0, maxInFlight: 0, pageSize: 100 };
  let ids = 1000;
  // 続きの位置は、クエリに入れるとエンコードが要る文字を含める
  const list = (res, results, cursor) => {
    const start = cursor ? Number(cursor.split(' ')[1]) : 0;
    const next = start + state.pageSize;
    const more = next < results.length;
    replyJson(res, 200, { results: results.slice(start, next), has_more: more, next_cursor: more ? `続き&= ${next} +/*'()~` : null });
  };
  const add = (id, dataSource, properties, extra = {}) => {
    const page = { id, last_edited_time: '2026-11-29T00:00:00.000Z', parent: { type: 'data_source_id', data_source_id: dataSource },
      properties: { 'チーム': { select: { name: TEAM } }, ...properties }, ...extra };
    pages.set(id, page);
    blocks.set(id, []);
    return page;
  };
  const answer = (req, res, body) => {
    const url = new URL(req.url, 'http://notion');
    const [, version, kind, id, tail] = url.pathname.split('/');
    assert.equal(version, 'v1');
    const input = body ? JSON.parse(body) : null;
    if (kind === 'data_sources') {
      const { property, select, url: source } = input.filter;
      const rows = [...pages.values()].filter((page) => page.parent.data_source_id === id);
      return list(res, rows.filter((page) => (property === 'チーム' ? page.properties['チーム']?.select?.name === select.equals
        : page.properties['出典']?.url === source.equals)), input.start_cursor);
    }
    if (kind === 'pages' && req.method === 'POST') return replyJson(res, 200, add(uuid(++ids), input.parent.data_source_id, input.properties));
    if (kind === 'pages') {
      const page = pages.get(id);
      if (!page) return replyJson(res, 404, { message: 'SENSITIVE_UPSTREAM' });
      if (req.method === 'PATCH') Object.assign(page.properties, input.properties);
      return replyJson(res, 200, page);
    }
    if (kind === 'blocks' && tail === 'children') {
      const children = blocks.get(id) ?? [];
      if (req.method === 'PATCH') {
        children.push(...input.children.map((child) => ({ ...child, id: uuid(++ids) })));
        blocks.set(id, children);
      }
      return list(res, children, url.searchParams.get('start_cursor'));
    }
    if (kind === 'blocks') {
      for (const children of blocks.values()) {
        const index = children.findIndex((child) => child.id === id);
        if (index < 0) continue;
        if (req.method === 'PATCH') Object.assign(children[index], input);
        else children.splice(index, 1);
        return replyJson(res, 200, { id });
      }
    }
    if (kind === 'comments' && req.method === 'POST') {
      const items = comments.get(input.parent.page_id) ?? [];
      items.push({ rich_text: input.rich_text });
      comments.set(input.parent.page_id, items);
      return replyJson(res, 200, {});
    }
    if (kind === 'comments') return list(res, comments.get(url.searchParams.get('block_id')) ?? [], url.searchParams.get('start_cursor'));
    return replyJson(res, 404, {});
  };
  const upstream = await fakeUpstream(async (req, res, body) => {
    state.inFlight += 1;
    state.maxInFlight = Math.max(state.maxInFlight, state.inFlight);
    try {
      if (state.delayMs) await new Promise((ok) => setTimeout(ok, state.delayMs));
      const index = faults.findIndex((fault) => fault.method === req.method && fault.path.test(req.url));
      if (index < 0) return answer(req, res, body);
      const [fault] = faults.splice(index, 1);
      // commit: 相手は処理を終えたが、応答がこちらに正しく届かない
      if (fault.commit) answer(req, { writeHead() {}, end() {} }, body);
      if (fault.before) await fault.before();
      if (fault.cut) return req.socket.destroy();
      if (fault.status === undefined) return answer(req, res, body);
      res.writeHead(fault.status, { 'content-type': 'application/json', ...fault.headers });
      return res.end(fault.body ?? '{"message":"SENSITIVE_UPSTREAM"}');
    } finally {
      state.inFlight -= 1;
    }
  }, { headers: ['authorization', 'content-type', 'accept', 'notion-version'] });
  let recorded = 0;
  return {
    ...upstream, pages, blocks, comments, state, add,
    fail: (method, path, fault) => faults.push({ method, path, ...fault }),
    pending: () => faults.length,
    calls: () => upstream.requests.length,
    /** 前に記録してから後に受けた要求を記録する。 */
    record(kit, label) {
      const received = upstream.requests.slice(recorded);
      recorded = upstream.requests.length;
      kit.record(`${label}: upstream count`, received.length);
      for (const request of received) kit.record(`${label}: upstream`, request);
    },
  };
}

const QUERY = /^\/v1\/data_sources\/[^/]+\/query$/;
const CREATE = /^\/v1\/pages$/;
const COMMENT = /^\/v1\/comments/;

async function setupNotion(env, helperEnv) {
  const notion = await fakeNotion();
  return { notion, env, helperEnv, originMap: { 'https://api.notion.com': notion.url }, cleanup: notion.close };
}

/** project を 1 つ作り、その設定・同期の送り口を返す。 */
async function openProject(kit, name, { auth = {} } = {}) {
  const { notion } = kit.setup;
  const { project } = await kit.seed('POST', '/api/projects', { name, org_id: 'org' });
  const P = `/api/projects/${project.id}/notion-sync`;
  const call = (label, method, path, status, options = {}) => kit.request(`${name}: ${label}`, { method, path: P + path, status, headers: auth, ...options });
  return {
    id: project.id, call,
    configure: (dataSourceId, extra = {}) => call('configure', 'PUT', '', 200, { body: { dataSourceId, team: TEAM, autoSync: false, ...extra } }),
    /** 同期して、応答・代役が受けた要求・設定の状態を記録する。 */
    run: async (label, status = 200, options = {}) => {
      const res = await call(label, 'POST', '/run', status, options);
      notion.record(kit, `${name}: ${label}`);
      await call(`status after ${label}`, 'GET', '', 200);
      assert.equal(notion.pending(), 0, `${label}: a planned failure was not used`);
      assert.doesNotMatch(res.body, /SENSITIVE_UPSTREAM|mock-notion-token/);
      return res;
    },
    sql: (query, args = []) => kit.db.query(query, args),
  };
}

const TABLES = {
  settings: 'SELECT s.* FROM notion_sync_settings s JOIN projects p ON p.id = s.project_id ORDER BY p.name',
  outbox: 'SELECT p.name, o.* FROM notion_sync_outbox o JOIN projects p ON p.id = o.project_id ORDER BY p.name, o.entity_kind, o.payload, o.source_url',
  versions: 'SELECT p.name, v.* FROM notion_fragment_versions v JOIN projects p ON p.id = v.project_id ORDER BY p.name, v.page_id, v.edited_at',
  fragments: 'SELECT p.name, f.* FROM spec_fragments f JOIN projects p ON p.id = f.project_id ORDER BY p.name, f.source, f.source_event_id',
  audit: 'SELECT * FROM audit_log ORDER BY id',
};
async function dumpTables(kit) {
  for (const [label, sql] of Object.entries(TABLES)) await kit.dump(label, sql);
}

const insertSpec = (p, id, { code = id, title = `仕様 ${id}`, description = null, measurements = [], contracts = [] } = {}) => p.sql(
  `INSERT INTO specs(id,project_id,code,title,description,measurements,contracts,created_by) VALUES($1,$2,$3,$4,$5,$6,$7,'u')`,
  [id, p.id, code, title, description, JSON.stringify(measurements), JSON.stringify(contracts)]);
const insertSprint = (p, id, { title = `計画 ${id}`, goal = '', at = '2026-11-29T00:00:00.000Z' } = {}) => p.sql(
  "INSERT INTO spec_sprints(id,project_id,title,goal,created_by,created_at) VALUES($1,$2,$3,$4,'u',$5)", [id, p.id, title, goal, at]);

/** 設定の検査と、設定・同期の前提の失敗。 */
async function settings(kit) {
  const { notion } = kit.setup;
  const p = await openProject(kit, 'settings');
  await p.call('before configuration', 'GET', '', 200);
  await p.call('run before configuration', 'POST', '/run', 409);
  await p.call('release before configuration', 'POST', '/retry-confirmed-absent', 409, { body: { kind: 'spec', entityId: 's', confirmedAbsent: true } });
  const valid = { dataSourceId: board(1), team: TEAM, autoSync: true };
  const invalid = { 'extra key': { ...valid, extra: 1 }, 'bad id': { ...valid, dataSourceId: 'zz' }, 'upper prefix': { ...valid, dataSourceId: `COLLECTION://${board(1)}` },
    'blank team': { ...valid, team: ' 　' }, 'long team': { ...valid, team: 'あ'.repeat(101) }, 'no autoSync': { dataSourceId: board(1), team: TEAM },
    'number autoSync': { ...valid, autoSync: 1 }, array: [] };
  for (const [name, body] of Object.entries(invalid)) await p.call(`invalid: ${name}`, 'PUT', '', 400, { body });
  await p.call('invalid: not JSON', 'PUT', '', 400, { raw: '{' });
  await p.call('invalid: empty', 'PUT', '', 400);
  await p.call('body limit', 'PUT', '', 500, { body: { ...valid, team: 'x'.repeat(4096) } });
  await p.call('compact upper id with prefix', 'PUT', '', 200, { body: { ...valid, dataSourceId: ` collection://${board(1).replaceAll('-', '').toUpperCase()} `, team: ` ${'😀'.repeat(50)} ` } });
  await p.call('replace', 'PUT', '', 200, { body: valid });
  await p.run('empty board');

  const other = await openProject(kit, 'settings-other');
  await other.call('team in use', 'PUT', '', 409, { body: valid });
  await other.call('other team', 'PUT', '', 200, { body: { ...valid, team: '別' } });
  await other.call('move into the used team', 'PUT', '', 409, { body: valid });
  for (const [name, body] of Object.entries({ 'not confirmed': { kind: 'spec', entityId: 's', confirmedAbsent: false }, 'unknown kind': { kind: 'x', entityId: 's', confirmedAbsent: true },
    'empty entity': { kind: 'spec', entityId: '', confirmedAbsent: true }, extra: { kind: 'spec', entityId: 's', confirmedAbsent: true, x: 1 } })) {
    await p.call(`release: ${name}`, 'POST', '/retry-confirmed-absent', 400, { body });
  }
  await p.call('release: nothing is held', 'POST', '/retry-confirmed-absent', 404, { body: { kind: 'spec', entityId: 's', confirmedAbsent: true } });

  // 同じ project の同期は 1 つずつ。鍵の文字列は Node 版と C++ 版で同じなので、別の接続が持っていれば両方が断る
  const key = `praeforma:notion:${p.id}`;
  await kit.db.query('SELECT pg_advisory_lock(hashtextextended($1, 0))', [key]);
  await p.call('locked elsewhere: run', 'POST', '/run', 409);
  await p.call('locked elsewhere: configure', 'PUT', '', 409, { body: valid });
  await p.call('locked elsewhere: read', 'GET', '', 200);
  await kit.db.query('SELECT pg_advisory_unlock(hashtextextended($1, 0))', [key]);
  notion.state.delayMs = 400;
  const before = notion.calls();
  const slow = p.call('slow run', 'POST', '/run', 200);
  await kit.until('the slow run reaches the upstream', () => notion.calls() > before);
  const busy = await kit.request('settings: busy', { method: 'POST', path: `/api/projects/${p.id}/notion-sync/run`, status: 409 }).catch((e) => e);
  await slow;
  if (busy instanceof Error) throw busy;
  notion.state.delayMs = 0;
  await p.run('after the lock is released');

  await kit.request('unknown project', { method: 'GET', path: '/api/projects/none/notion-sync', status: 403 });
  await p.call('trailing slash', 'POST', '/run/', 404);
  await kit.db.query('UPDATE projects SET deleted_at = now() WHERE id = $1', [other.id]);
  await other.call('deleted project', 'GET', '', 404);
  await other.call('deleted project: run', 'POST', '/run', 404);
}

/** カードの取り込み、訂正、途中の変更、処理結果のコメント。 */
async function importing(kit) {
  const { notion } = kit.setup;
  const p = await openProject(kit, 'import');
  await p.configure(board(2));
  const title = (value) => ({ '概要': { title: [text(value)] } });
  const human = notion.add(uuid(1), board(2), { '概要': { title: [plain('  仕様案 '), text('😀')] }, '出典': { url: null } });
  notion.blocks.set(human.id, [
    paragraph('原文\n2 回'), { type: 'heading_1', heading_1: { rich_text: [plain('見出し'), text('続き')] }, has_children: true, id: uuid(101) },
    { type: 'code', code: { rich_text: [text('let a = 1;')], caption: [text('例')] } }, { type: 'table_row', table_row: { cells: [[text('a')], [], [text('b'), text('c')]] } },
    { type: 'child_page', child_page: { title: '子ページ' }, has_children: true, id: uuid(102) }, { type: 'equation', equation: { expression: 'x^2' } },
    { type: 'synced_block', synced_block: { synced_from: null }, has_children: true, id: uuid(103) }, { type: 'divider', divider: {} }, { type: 'unsupported' },
  ]);
  notion.blocks.set(uuid(101), [paragraph('入れ子', { has_children: true, id: uuid(104) })]);
  notion.blocks.set(uuid(104), [paragraph('さらに中')]);
  for (const id of [102, 103]) notion.blocks.set(uuid(id), [paragraph('読まない')]);
  notion.add(uuid(2), board(2), { ...title('Pf のカード'), '出典': { url: 'https://pf.example.test/projects/p?tab=x&pfEntity=spec%3As1' } });
  notion.add(uuid(3), board(2), { ...title('人の出典'), '出典': { url: 'https://pf.example.test/projects/p?pfEntity=spec' } });
  notion.add(uuid(4), board(2), title('捨てたカード'), { in_trash: true });
  notion.add(uuid(5), board(2), title('しまったカード'), { archived: true });
  notion.add(uuid(6), board(2), title(' \u3000\n'));
  notion.add(uuid(7), board(2), { ...title('別のチーム'), 'チーム': { select: { name: '別' } } });
  notion.add(uuid(8).replaceAll('-', ''), board(2), title('ハイフン無しの id')).id = uuid(8).replaceAll('-', '');
  notion.pages.set(uuid(8), notion.pages.get(uuid(8).replaceAll('-', '')));
  notion.pages.delete(uuid(8).replaceAll('-', ''));
  notion.state.pageSize = 2;
  await p.run('first import (paged)');
  notion.state.pageSize = 100;
  await p.run('nothing new');
  human.last_edited_time = '2026-11-29T00:01:00.000Z';
  await p.run('only metadata changed');
  notion.blocks.set(human.id, [paragraph('原文\n3 回')]);
  human.last_edited_time = '2026-11-29T09:02:00.5+09:00';
  await p.run('older edit than the latest');
  human.last_edited_time = '2026-11-30T00:02:00.123Z';
  await p.run('correction');
  notion.fail('GET', new RegExp(`^/v1/pages/${human.id}$`), { before: () => { human.last_edited_time = '2026-11-30T00:04:00.000Z'; } });
  human.last_edited_time = '2026-11-30T00:03:00.000Z';
  notion.blocks.set(human.id, [paragraph('途中で変わる')]);
  await p.run('the card changes while it is read');
  await p.run('the changed card is read again');

  // 処理結果のコメント。確定していない案のものは送らない
  const { rows } = await p.sql("SELECT id, source_event_id FROM spec_fragments WHERE project_id=$1 ORDER BY created_at, source_event_id", [p.id]);
  await p.sql("INSERT INTO spec_reconstructions(id,project_id,payload,confirmed_version) VALUES('r1',$1,'{}','0.2.0'),('r2',$1,'{}',NULL)", [p.id]);
  for (const [i, row] of rows.entries()) {
    const [reconstruction, disposition, reason] = i === 0 ? ['r1', 'rejected', '別案を採用\n二行目'] : i === 1 ? ['r1', 'integrated', null] : ['r2', 'rejected', '未確定'];
    await p.sql('INSERT INTO spec_reconstruction_fragments(fragment_id,reconstruction_id,disposition,reason) VALUES($1,$2,$3,$4)', [row.id, reconstruction, disposition, reason]);
  }
  notion.fail('POST', COMMENT, { status: 500, commit: true });
  await p.run('comment is stored but answered 500', 502);
  await p.run('the stored comment is recognized');
  await p.run('comments are not sent twice');
  await p.sql("UPDATE spec_reconstructions SET confirmed_version='0.3.0' WHERE id='r2'");
  notion.fail('POST', COMMENT, { cut: true, before: () => kit.dump('outbox when the comment arrives', "SELECT entity_kind, create_state FROM notion_sync_outbox WHERE delivered_payload IS NULL") });
  await p.run('comment response is lost', 502);
  await p.run('lost comment is held');
  const { rows: [held] } = await p.sql("SELECT entity_id FROM notion_sync_outbox WHERE project_id=$1 AND create_state='uncertain'", [p.id]);
  await p.call('release the comment', 'POST', '/retry-confirmed-absent', 200, { body: { kind: 'disposition', entityId: held.entity_id, confirmedAbsent: true } });
  await p.run('released comment is sent');
  notion.fail('GET', COMMENT, { status: 403 });
  await p.sql("UPDATE spec_reconstruction_fragments SET reason='理由を直した' WHERE reconstruction_id='r2'");
  await p.run('comments cannot be read');
}

const MEASUREMENT = { id: 'm1', subject: '戦闘', metric: '応答', unit: 'ms', method: '計る', period: '7 日', target: '200ms 以下',
  observed: { value: 1.50, unit: 'ms', observedAt: '2026-11-01', ref: 'ログ' } };
const CONTRACT = { id: 'c1', subject: '', condition: '勝つ', judgement: '記録', reward: { content: '金貨', amount: 1e21, unit: '枚' }, grantTiming: '直後', exceptions: '' };

/** 仕様とスプリントの公開、作り直しの防止、人が書いた値の保持。 */
async function publishing(kit) {
  const { notion } = kit.setup;
  const p = await openProject(kit, 'publish');
  await p.configure(board(3));
  // UTF-16 で 1000・12000 の境目にサロゲートの対が来る長さ。12000 文字ずつのブロックは 6 個になり、5 個と 1 個に分けて足す
  const long = `${'a'.repeat(999)}😀${'漢'.repeat(10990)}${'😀"\\'.repeat(15001)}`;
  await insertSpec(p, 's1', { code: 'S-1 あ&=', title: '仕様😀'.repeat(300), description: long,
    measurements: [MEASUREMENT, { ...MEASUREMENT, id: 'm2', subject: '', method: '', period: '', target: '', observed: null }],
    contracts: [CONTRACT, { ...CONTRACT, id: 'c2', reward: { content: '', amount: null, unit: null } }] });
  await insertSpec(p, 's2', { code: 'S-0' });
  await p.sql(`INSERT INTO spec_acceptance(id,spec_id,text,level,expression,kind,enabled,ordinal) VALUES
    ('a1','s1','クリックで加点','event','event.click > 0','positive',true,2),('a2','s1','戻らない','manual',NULL,'negative',false,1),('a3','s1','空の式','manual','','positive',true,3)`);
  await insertSprint(p, 't1', { title: '計画', goal: '到達目標' });
  // 出典の断片と実装状態
  await p.sql(`INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by,implementation_state) VALUES
    ('f1',$1,'x','pf','e1','u','implemented'),('f2',$1,'y','pf','e2','u','unimplemented'),('f3',$1,'z','pf','e3','u','implemented')`, [p.id]);
  await p.sql("INSERT INTO spec_reconstructions(id,project_id,payload,confirmed_version) VALUES('q1',$1,'{}','0.1.0')", [p.id]);
  await p.sql("INSERT INTO spec_reconstruction_fragments(fragment_id,reconstruction_id,disposition) VALUES('f1','q1','integrated'),('f2','q1','integrated'),('f3','q1','rejected')");
  const changes = [{ id: 's1', after: { fragmentIds: ['f2', 'f1', 'f3', 'f2', 'none'] } }, { after: {} }, { id: 's2', after: null }];
  await p.sql("INSERT INTO spec_version_logs(id,project_id,version,revision,kind,payload,created_at) VALUES('l1',$1,'9.9.9',99,'reconstruction',$2,'2026-11-29')", [p.id, JSON.stringify({ changes })]);
  await p.sql("INSERT INTO spec_sprint_fragments(fragment_id,sprint_id,added_by,added_at) VALUES('f1','t1','u','2026-11-29'),('f2','t1','u','2026-11-29')");

  notion.fail('POST', CREATE, { status: 500, commit: true });
  await p.run('create is stored but answered 500', 502);
  await p.run('the stored page is attached');
  await p.run('nothing is sent twice');
  await kit.dump('outbox after publishing', "SELECT entity_kind, entity_id, source_url, page_id, payload = delivered_payload AS done, create_state FROM notion_sync_outbox ORDER BY 1, 2");

  // 人が付けたタグ・担当者・本文は残し、題名と Pf のブロックだけを直す
  const { rows } = await p.sql("SELECT entity_id, page_id FROM notion_sync_outbox WHERE project_id=$1", [p.id]);
  const pageOf = (entity) => rows.find((row) => row.entity_id === entity).page_id;
  const first = notion.pages.get(pageOf('s1'));
  first.properties['タグ'] = { multi_select: [{ id: 'tag-1', name: '機能' }, { id: 'tag-2', name: '急ぎ' }] };
  first.properties['担当者'] = { people: [{ id: 'human' }] };
  notion.blocks.get(first.id).splice(1, 0, { id: uuid(500), ...paragraph('人の追記') });
  notion.blocks.get(first.id).push({ id: uuid(501), type: 'code', code: { caption: [text('Pf 仕様要件 s1 · 1')], rich_text: [text('重複')] } },
    { id: uuid(502), type: 'code', code: { caption: [text('Pf 仕様要件 s1 · 01')], rich_text: [text('人のブロック')] } },
    { id: uuid(503), type: 'code', code: { rich_text: [text('見出し無し')] } });
  await p.sql("UPDATE specs SET title='新版',description='短くした',version=2 WHERE id='s1'");
  await p.run('update keeps what people wrote');
  kit.record('blocks after the update', notion.blocks.get(first.id));
  kit.record('properties after the update', first.properties);

  // 移された・しまわれた・消えたカードには書かない
  const edit = (title) => p.sql("UPDATE specs SET title=$1,description=$1 WHERE id='s2'", [title]);
  const second = notion.pages.get(pageOf('s2'));
  await edit('別のチームへ移った');
  second.properties['チーム'] = { select: { name: '別' } };
  await p.run('moved to another team');
  second.properties['チーム'] = { select: { name: TEAM } };
  second.archived = true;
  await p.run('archived');
  delete second.archived;
  second.parent = { type: 'page_id', page_id: uuid(1) };
  await p.run('moved to another parent');
  second.parent = { type: 'data_source_id', data_source_id: board(3) };
  notion.pages.delete(second.id);
  await p.run('page is gone');
  notion.pages.set(second.id, second);
  notion.fail('PATCH', /^\/v1\/blocks\//, { status: 503 });
  await p.run('block write is answered 503', 502);
  await p.run('delivery is resumed');

  // 作成の応答が切れ、相手にも無い → 保留 → 確認して再送
  await insertSpec(p, 's3');
  await insertSpec(p, 's4');
  // 送る前に「結果が分からない」と書いてあること (送信中に落ちても二重に作らない)
  notion.fail('POST', CREATE, { cut: true, before: () => kit.dump('outbox when the create arrives', "SELECT entity_id, create_state FROM notion_sync_outbox WHERE entity_id='s3'") });
  await p.run('create response is lost', 502);
  await p.run('lost create is held, the rest continues');
  const release = { kind: 'spec', entityId: 's3', confirmedAbsent: true };
  await p.call('release another entity', 'POST', '/retry-confirmed-absent', 404, { body: { ...release, entityId: 's4' } });
  await p.call('release', 'POST', '/retry-confirmed-absent', 200, { body: release });
  await p.call('release twice', 'POST', '/retry-confirmed-absent', 404, { body: release });
  await p.run('released create is sent');
  // 断られた作成は保留にせず、次の回でもう一度送る
  await insertSpec(p, 's5');
  await insertSpec(p, 's6');
  notion.fail('POST', CREATE, { status: 400 });
  notion.fail('POST', CREATE, { status: 422 });
  await p.run('creates are rejected');
  await p.run('rejected creates are sent again');
  // 同じ出典のカードが 2 枚あれば、どちらにも書かない
  await insertSprint(p, 't2');
  const source = `https://pf.example.test/projects/${p.id}?tab=specs&spec_kind=sprint&sprint=t2&pfEntity=sprint%3At2`;
  for (const n of [600, 601]) notion.add(uuid(n), board(3), { '出典': { url: source } });
  await p.run('two pages share the source');
  notion.pages.delete(uuid(601));
  await p.run('one page is left');
  // 応答の形が違う作成 (id が無い) は、結果が分からない
  await insertSpec(p, 's7');
  notion.fail('POST', CREATE, { status: 200, body: '{}' });
  await p.run('create without an id', 502);
  await p.sql("UPDATE specs SET deleted_at=now() WHERE id='s7'");
  // 途中の 429 では、作成を保留にせずに止める
  await insertSpec(p, 's8');
  notion.fail('POST', CREATE, { status: 429, headers: { 'retry-after': '1' } });
  await p.run('create is rate limited', 429);
  await kit.dump('outbox after 429', "SELECT entity_id, create_state, page_id FROM notion_sync_outbox WHERE entity_id IN ('s7','s8') ORDER BY 1");
  await new Promise((ok) => setTimeout(ok, 1100));
  await p.run('create after the wait');
  // 保存済みの計測が形を外れていれば、公開せずに止める
  await p.sql(`UPDATE specs SET measurements='[{"id":"x"}]' WHERE id='s2'`);
  await p.run('stored terms are broken', 500);
}

/** 上流の失敗と、形の違う応答。 */
async function failures(kit) {
  const { notion } = kit.setup;
  const p = await openProject(kit, 'failures');
  await p.configure(board(4));
  for (const status of [400, 401, 403, 404]) {
    notion.fail('POST', QUERY, { status });
    await p.run(`query ${status}`, 502);
  }
  for (const status of [408, 409, 500, 503]) {
    notion.fail('POST', QUERY, { status });
    await p.run(`query ${status}`, 502);
  }
  notion.fail('POST', QUERY, { cut: true });
  await p.run('query is cut', 502);
  notion.fail('POST', QUERY, { status: 302, headers: { location: '/v1/pages' } });
  await p.run('query is redirected', 502);
  const page = { id: uuid(1), last_edited_time: '2026-11-29T00:00:00.000Z', properties: { 'チーム': { select: { name: TEAM } }, '概要': { title: [text('題名')] } } };
  const rows = (results, extra = {}) => JSON.stringify({ results, has_more: false, next_cursor: null, ...extra });
  for (const [label, body, status] of [
    ['not JSON', '<html>', 502], ['empty body', '', 502], ['null', 'null', 500], ['no results', '{}', 502], ['no has_more', '{"results":[]}', 502],
    ['no cursor', rows([], { has_more: true }), 502], ['null row', rows([null]), 500], ['row without properties', rows([{ id: uuid(1) }]), 500],
    ['bad page id', rows([{ ...page, id: 'x' }]), 502], ['page id is a number', rows([{ ...page, id: 1 }]), 500],
    ['bad edited time', rows([{ ...page, last_edited_time: 'x' }]), 502], ['no edited time', rows([{ ...page, last_edited_time: undefined }]), 502],
    ['team is not an object', rows([{ ...page, properties: { 'チーム': { select: 'x' } } }]), 200],
  ]) {
    notion.fail('POST', QUERY, { status: 200, body });
    await p.run(`query answers ${label}`, status);
  }
  const card = notion.add(uuid(1), board(4), { '概要': { title: [text('題名')] } });
  notion.state.pageSize = 0;
  await p.run('the same cursor again', 502);
  notion.state.pageSize = 100;
  notion.blocks.set(card.id, [paragraph('x', { has_children: true, id: card.id })]);
  await p.run('blocks refer to themselves', 502);
  notion.blocks.set(card.id, [{ type: 'paragraph', paragraph: { rich_text: 'x' } }]);
  await p.run('rich_text is not an array', 500);
  notion.blocks.set(card.id, [paragraph('NUL \0')]);
  await p.run('NUL cannot be stored', 500);
  delete card.properties['概要'];
  notion.blocks.set(card.id, []);
  await p.run('card without a title', 502);
  notion.pages.delete(card.id);

  // 429: Retry-After まで送らない。待ち時間は DB にもプロセスにも残る
  const limited = async (label, calls) => {
    const before = notion.calls();
    const res = await p.run(label, 429);
    assert.equal(notion.calls() - before, calls);
    // 見出しは、直接つないだ 2 つの構成で確かめる (本文の retryAt は 3 つとも比べている)
    if (kit.mode !== 'fwd') assert.match(res.headers['retry-after'], /^[12]$/);
  };
  notion.fail('POST', QUERY, { status: 429, headers: { 'retry-after': '2' } });
  await limited('rate limited', 1);
  await limited('still limited', 0);
  await p.sql('UPDATE notion_sync_settings SET retry_at=NULL WHERE project_id=$1', [p.id]);
  await limited('limited by the process', 0);
  await new Promise((ok) => setTimeout(ok, 2100));
  await p.run('after the wait');
}

/** 100 件を超えるスプリントを、新しい順に最後まで読む。 */
async function manySprints(kit) {
  const p = await openProject(kit, 'many');
  await p.configure(board(5));
  for (let i = 0; i < 101; i += 1) await insertSprint(p, `n${String(i).padStart(3, '0')}`, { at: `2026-11-${String(1 + (i % 28)).padStart(2, '0')}` });
  await p.run('101 sprints');
}

const suites = { settings, import: importing, publish: publishing, failures, many: manySprints };

export default [
  ...Object.entries(suites).map(([name, run]) => ({
    name: `04-notion-sync-${name}`,
    // 前後の空白は token から除く
    setup: () => setupNotion({ PRAEFORMA_NOTION_TOKEN: ` ${TOKEN} ` }),
    async run(kit) {
      await run(kit);
      await dumpTables(kit);
    },
  })),
  {
    name: '04-notion-sync-no-token',
    setup: () => setupNotion({ PRAEFORMA_NOTION_TOKEN: ' ', PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS: '1' }),
    async run(kit) {
      const p = await openProject(kit, 'no-token');
      await p.configure(board(1), { autoSync: true });
      await p.run('without a token', 409);
      // 定期同期も始まらない (間隔は 1 秒)
      await new Promise((ok) => setTimeout(ok, 1500));
      kit.setup.notion.record(kit, 'periodic without a token');
      await dumpTables(kit);
    },
  },
  {
    // 取り込んだ断片は、手動でも定期でも管理イベントを 1 回だけ送る (送信は 08)
    name: '04-notion-sync-events',
    async setup() {
      const events = await fakeUpstream((_req, res) => replyJson(res, 200, {}));
      const setup = await setupNotion({ PRAEFORMA_NOTION_TOKEN: TOKEN, PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS: '1', CONCORDIA_MANAGEMENT_EVENTS_URL: `${events.url}/events` },
        { PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS: '0', CONCORDIA_MANAGEMENT_EVENTS_URL: 'off' });
      return { ...setup, events, cleanup: () => { events.close(); setup.cleanup(); } };
    },
    async run(kit) {
      const { notion, events } = kit.setup;
      const p = await openProject(kit, 'events');
      await p.configure(board(1));
      const imported = async (label, n) => {
        await kit.until(label, () => events.requests.length >= n);
        // 余分なイベントが続かないこと
        await new Promise((ok) => setTimeout(ok, 300));
        assert.equal(events.requests.length, n, label);
        // id と時刻から決まる値は、確かめてから記号にして比べる
        const request = events.requests[n - 1];
        const event = JSON.parse(request.body);
        const key = createHash('sha256').update(JSON.stringify([p.id, event.target_key.replace('spec/', ''), 'fragment:created'])).digest('hex');
        assert.equal(event.event_key, `pf:spec:${key}`);
        assert.ok(Math.abs(event.observed_at - Date.now()) < 60_000, label);
        kit.record(label, { ...request, body: request.body.replace(key, '<key>').replace(String(event.observed_at), '<at>') });
      };
      notion.add(uuid(1), board(1), { '概要': { title: [text('題名 1')] } });
      await p.run('manual import');
      await imported('event of the manual import', 1);
      await p.run('nothing new');
      notion.add(uuid(2), board(1), { '概要': { title: [text('題名 2')] } });
      await startAutoSync(kit, [p]);
      await imported('event of the periodic import', 2);
      await kit.db.query('UPDATE notion_sync_settings SET auto_sync=0');
      await kit.dump('fragments', 'SELECT content, source FROM spec_fragments ORDER BY content');
    },
  },
  {
    name: '04-notion-sync-periodic',
    setup: () => setupNotion({ PRAEFORMA_NOTION_TOKEN: TOKEN, PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS: '1' }, { PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS: '0' }),
    async run(kit) {
      const { notion } = kit.setup;
      const names = ['auto-1 failing', 'auto-2', 'manual', 'auto-3 no longer a planner'];
      const projects = [];
      for (const [i, name] of names.entries()) {
        const p = await openProject(kit, name);
        projects.push(p);
        await insertSpec(p, `p${i}`);
        if (i === 3) await p.sql("INSERT INTO notion_sync_settings(project_id,data_source_id,team,auto_sync,configured_by) VALUES($1,$2,$3,1,'someone')", [p.id, board(i), TEAM]);
        else await p.sql("INSERT INTO notion_sync_settings(project_id,data_source_id,team,auto_sync,configured_by) SELECT $1,$2,$3,0,user_id FROM project_members WHERE project_id=$1", [p.id, board(i), TEAM]);
      }
      // 1 回目の途中で次の時刻が来る遅さにして、重ならないことを見る
      notion.state.delayMs = 250;
      notion.fail('POST', QUERY, { status: 403 });
      await startAutoSync(kit, projects.slice(0, 2));
      const done = async () => {
        const { rows } = await kit.db.query('SELECT count(*)::int AS n FROM notion_sync_settings WHERE last_run_at IS NOT NULL');
        return rows[0].n === 2;
      };
      await kit.until('both projects are synchronized', done);
      // 次の回を始めさせない
      await kit.db.query('UPDATE notion_sync_settings SET auto_sync=0');
      const requests = notion.requests.length;
      notion.record(kit, 'periodic');
      await new Promise((ok) => setTimeout(ok, 1500));
      assert.equal(notion.requests.length, requests, 'a pass started after auto sync was turned off');
      assert.equal(notion.state.maxInFlight, 1);
      await kit.request('status', { method: 'GET', path: `/api/projects/${projects[1].id}/notion-sync`, status: 200 });
      await dumpTables(kit);
    },
  },
  {
    name: '04-notion-sync-multi-user',
    multiUser: true,
    setup: () => setupNotion({ PRAEFORMA_NOTION_TOKEN: TOKEN }),
    async run(kit) {
      const { notion } = kit.setup;
      const bearer = async (user) => ({ authorization: `Bearer ${await kit.cernere.token(user)}` });
      const owner = await bearer('user-owner');
      kit.seedHeaders = owner;
      const p = await openProject(kit, 'roles', { auth: owner });
      const other = await openProject(kit, 'other', { auth: owner });
      for (const role of ['planner', 'designer', 'programmer', 'reviewer', 'viewer']) {
        await kit.db.query('INSERT INTO project_members(id,project_id,user_id,role) VALUES($1,$2,$3,$4)', [`m-${role}`, p.id, `user-${role}`, role]);
      }
      const body = { dataSourceId: board(1), team: TEAM, autoSync: true };
      const release = { kind: 'spec', entityId: 's1', confirmedAbsent: true };
      const routes = [['GET', ''], ['PUT', '', body], ['POST', '/run'], ['POST', '/retry-confirmed-absent', release]];
      const everyRoute = async (who, headers, status, target = p) => {
        for (const [method, path, sent] of routes) await target.call(`${who} ${method} ${path}`, method, path, status, { headers, body: sent });
      };
      await everyRoute('no token', {}, 401);
      await everyRoute('outsider', await bearer('user-outsider'), 403);
      for (const role of ['designer', 'programmer', 'reviewer', 'viewer']) await everyRoute(role, await bearer(`user-${role}`), 403);
      const planner = await bearer('user-planner');
      await everyRoute('planner of another project', planner, 403, other);
      // role は本文の上限より先に見る
      await p.call('viewer with a large body', 'PUT', '', 403, { headers: await bearer('user-viewer'), body: { x: 'x'.repeat(5000) } });
      notion.add(uuid(1), board(1), { '概要': { title: [text('企画案')] } });
      await insertSpec(p, 's1');
      await p.call('planner PUT', 'PUT', '', 200, { headers: planner, body });
      await p.call('planner run', 'POST', '/run', 200, { headers: planner });
      await p.run('owner run');
      notion.record(kit, 'roles');
      await dumpTables(kit);
    },
  },
];

/** 1 つの問い合わせで同時に自動同期を入れる (片方だけの回が走らないようにする)。並びは project_id の順なので、失敗するのは先の 1 件。 */
async function startAutoSync(kit, projects) {
  await kit.db.query('UPDATE notion_sync_settings SET auto_sync=1 WHERE project_id = ANY($1)', [projects.map((p) => p.id)]);
}
