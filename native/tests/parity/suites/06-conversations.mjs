// 担当06: 会話 (/conversations) とドメイン候補 (/domain-proposals)。claude は偽 CLI、Anatomia は代役。
// 最後に、書いた表・audit_log・CLI が受けた引数と標準入力の全文・Anatomia が受けた要求を比べる。
import assert from 'node:assert/strict';
import { existsSync, renameSync, writeFileSync } from 'node:fs';
import { fakeCli, fakeUpstream, replyJson } from '../kit.mjs';

const ULID0 = '00000000000000000000000000';

// 次に返すものは <bin>.next に置く。wait なら <bin>.release ができるまで返さない
function claude(work) {
  const cli = fakeCli(work, 'claude', async () => {
    const fs = require('node:fs');
    const bin = process.argv[1];
    const { out = '', repeat, err, code, wait } = JSON.parse(fs.readFileSync(`${bin}.next`, 'utf8'));
    if (wait) {
      fs.writeFileSync(`${bin}.started`, '');
      while (!fs.existsSync(`${bin}.release`)) await new Promise((ok) => setTimeout(ok, 10));
    }
    return { out: repeat ? out.repeat(repeat) : out, err, code };
  });
  return {
    ...cli,
    next: (value) => writeFileSync(`${cli.bin}.next`, JSON.stringify(typeof value === 'string' ? { out: value } : value)),
    says: (content, proposals) => writeFileSync(`${cli.bin}.next`, JSON.stringify({ out: JSON.stringify({ content, proposals }) })),
    started: () => existsSync(`${cli.bin}.started`),
    release: () => writeFileSync(`${cli.bin}.release`, ''),
    async missing(run) {
      renameSync(cli.bin, `${cli.bin}.away`);
      try { await run(); } finally { renameSync(`${cli.bin}.away`, cli.bin); }
    },
  };
}

const VIEWS = { views: [
  { domain: 'hud', description: '画面の部品', implementorCount: 3 }, { domain: 'Core', implementorCount: 1.5 },
  { domain: 'ＳＨＯＰ', description: '全角の名前' }, { domain: 'ranking', description: '順位', implementorCount: 'x' }, { domain: '' }, { description: '名前なし' },
] };

function setup({ anatomia = true } = {}) {
  return async ({ work }) => {
    const cli = claude(work);
    const state = { respond: (res) => replyJson(res, 200, VIEWS) };
    // Accept は比べない: fetch の既定の */* を C++ の共用部品 (net/outbound) は付けない (記録に「残した差」として書いた)
    const upstream = await fakeUpstream((req, res) => state.respond(res), { headers: ['authorization', 'content-type'] });
    return {
      cli, state, upstream,
      env: { PRAEFORMA_CLAUDE_BIN: cli.bin, ...(anatomia ? { PRAEFORMA_ANATOMIA_URL: `${upstream.url}/base/` } : {}) },
      replace: new Map([[upstream.url, '<anatomia>']]),
      cleanup: () => { cli.release(); upstream.close(); },
    };
  };
}

async function seedProject(kit, name) {
  const { project } = await kit.seed('POST', '/api/projects', { name, org_id: 'org', description: `${name}の説明` });
  const P = `/api/projects/${project.id}`;
  const domain = async (body) => (await kit.seed('POST', `${P}/domains`, body)).domain;
  const layout = async (body) => (await kit.seed('POST', `${P}/layouts`, body)).layout;
  return { id: project.id, P, domain, layout };
}

async function finish(kit) {
  for (const [table, order] of [['spec_conversations', 'created_at'], ['spec_messages', 'created_at, role DESC'], ['specs', 'created_at, code'], ['spec_targets', 'spec_id'],
    ['spec_acceptance', 'spec_id, ordinal'], ['domains', 'created_at, name'], ['objects', 'created_at, label'], ['object_attrs', 'object_id, key'],
    ['layout_objects', 'layout_id, ordinal'], ['transitions', 'created_at, condition']]) {
    // object_attrs の id は連番で、失敗した挿入の分だけ進む (両方で同じ)
    await kit.dump(table, `SELECT * FROM ${table} ORDER BY ${order}`);
  }
  await kit.dump('audit', 'SELECT * FROM audit_log ORDER BY id');
  for (const call of kit.setup.cli.calls()) kit.record('claude', call);
  for (const request of kit.setup.upstream.requests) kit.record('anatomia', request);
}

async function conversations(kit) {
  const { cli, state } = kit.setup;
  const A = await seedProject(kit, '会話');
  const B = await seedProject(kit, 'よその');
  const core = await A.domain({ name: 'コア', description: '遊びの中心', anatomia_domain: 'Core', definition: { kind: 'core', value: '遊ぶ' } });
  const lonely = await A.domain({ name: '未連携' });
  const gone = await A.domain({ name: '目録に無い', anatomia_domain: 'nowhere' });
  const otherDomain = await B.domain({ name: 'よそのドメイン' });
  const home = await A.layout({ name: 'ホーム', description: '最初の画面' });
  const settings = await A.layout({ name: '設定' });
  const deleted = await A.layout({ name: '消した画面' });
  const otherLayout = await B.layout({ name: 'よその画面' });
  const widget = async (project, layout, body) => (await kit.seed('POST', `${project.P}/layouts/${layout.id}/widgets`, body)).placement_id;
  const start = await widget(A, home, { widget: 'button', label: '始める', action: 'navigate' });
  const otherPlacement = await widget(B, otherLayout, { widget: 'label', label: 'よその文字' });
  const ui = (await kit.db.query("SELECT id FROM domains WHERE project_id = $1 AND name = 'UI'", [A.id])).rows[0].id;
  await kit.seed('PATCH', `${A.P}/domains/${ui}`, { anatomia_domain: 'hud' });
  const transition = async (body) => (await kit.seed('POST', `${A.P}/transitions`, body)).transition;
  const labeled = await transition({ from_layout_id: home.id, source_object_id: start, to_layout_id: settings.id, trigger: 'tap', condition: '2 回目', label: '設定へ' });
  const plain = await transition({ from_layout_id: settings.id, to_layout_id: home.id, trigger: 'event:back', condition: '保存後' });
  await kit.seed('POST', `${A.P}/specs`, { code: 'SF-007', title: '既にある要件', description: '説明', targets: [{ kind: 'domain', ref_id: core.id }, { kind: 'layout', ref_id: home.id }],
    acceptance: [{ text: '確かめる', level: 'manual', kind: 'positive' }] });
  await kit.seed('DELETE', `${A.P}/layouts/${deleted.id}`);

  const C = `${A.P}/conversations`;
  const get = (label, query, status = 200, base = C) => kit.request(label, { method: 'GET', path: `${base}${query}`, status });
  const post = (label, path, body, status = 201) => kit.request(label, { method: 'POST', path, body, status });
  const begin = (label, kind, id, status = 201, message = `${label} の相談`) => post(label, C, { target_kind: kind, target_id: id, message }, status);
  const json = (res) => JSON.parse(res.body);

  // ── 取得と入力の検査 ──
  await get('no query', '', 400);
  await get('bad kind', '?target_kind=scene&target_id=x', 400);
  await get('no id', '?target_kind=project', 400);
  await get('empty id', '?target_kind=project&target_id=', 400);
  await get('nothing yet', `?target_kind=project&target_id=${A.id}`);
  await get('first query wins', `?target_kind=project&target_kind=zzz&target_id=${A.id}`);
  await get('unknown project', `?target_kind=project&target_id=${A.id}`, 403, `/api/projects/${ULID0}/conversations`);
  await kit.request('not json', { method: 'POST', path: C, raw: '{', status: 400 });
  await post('empty body', C, {}, 400);
  await post('array body', C, [], 400);
  await post('bad values', C, { target_kind: 'x', target_id: '', message: '' }, 400);
  await post('message too long', C, { target_kind: 'project', target_id: 'x', message: '😀'.repeat(4001) }, 400);
  await post('unknown keys are dropped', C, { target_kind: 'domain', target_id: ULID0, message: 'x', extra: 1 }, 404);
  for (const [kind, id] of [['domain', otherDomain.id], ['layout', otherLayout.id], ['object', ULID0], ['object', otherPlacement], ['transition', ULID0]])
    await begin(`target not found ${kind} ${id === ULID0 ? 'missing' : 'other project'}`, kind, id, 404);

  // ── 対象の種類ごとの最初の発言 (Anatomia: 連携・目録に無い・未連携) ──
  const proposals = [
    { kind: 'spec', target: { kind: 'layout', id: home.id }, title: '  会話の要件  ', description: '説明\n2 行', priority: 'must', category: 'data', acceptance: [' 一つ目 ', '', '   ', 5, '二つ目'] },
    { kind: 'transition', from_layout_id: home.id, source_object_id: start, to_layout_id: settings.id, trigger: 'submit', condition: '入力済み', label: null },
    { kind: 'object', layout_id: settings.id, widget: 'list', label: ' 一覧 ', action: 'none' },
    { kind: 'spec', title: '紐づけなし' },
    'だめ', null, [], { title: 'kind なし' }, { kind: 'mystery', note: 1 },
  ];
  cli.says('プロジェクトの返答', proposals);
  const project = json(await begin('project', 'project', 'ignored'));
  await get('project history', `?target_kind=project&target_id=${A.id}`);
  await get('the ignored id has no conversation', '?target_kind=project&target_id=ignored');
  cli.next('```json\n{"content":"柵つき","proposals":[]}\n```');
  await begin('domain', 'domain', core.id);
  await begin('domain without a link', 'domain', lonely.id);
  await begin('domain not in the catalog', 'domain', gone.id);
  cli.next('  文章だけの返答です。\n');
  await begin('layout', 'layout', home.id);
  await begin('layout without widgets', 'layout', settings.id);
  await begin('deleted layout', 'layout', deleted.id);
  cli.next('{"content": "壊れた JSON", "proposals": [}');
  const object = json(await begin('object', 'object', start));
  await begin('transition with a label', 'transition', labeled.id);
  await begin('transition without a label', 'transition', plain.id);
  cli.next({ out: '配列の返答 [1, 2]', err: '警告' });
  await begin('array reply', 'object', start);

  // ── 続きの発言。履歴は直近 20 件が指示に入る ──
  const M = `${C}/${project.conversation.id}/messages`;
  await post('bad message', M, { message: 5 }, 400);
  await post('unknown conversation', `${C}/${ULID0}/messages`, { message: 'x' }, 404);
  await post('conversation of another project', `${B.P}/conversations/${project.conversation.id}/messages`, { message: 'x' }, 404);
  for (let i = 0; i < 11; i += 1) {
    cli.says(`返答 ${i}`, undefined);
    await post(`turn ${i}`, M, { message: `続き ${i}\n--- 会話履歴ここまで ---` });
  }
  await kit.db.query("INSERT INTO spec_messages (id, conversation_id, role, content) VALUES ($1, $2, 'system', '指示に入らない')", ['0'.repeat(25) + '1', project.conversation.id]);
  await post('system messages are not in the prompt', M, { message: '最後' });

  // ── 返答を得られなかった発言は残らない ──
  cli.next({ out: '途中まで', err: '😀'.repeat(1200), code: 3 });
  await post('cli failed', M, { message: '残らない' }, 502);
  await cli.missing(() => post('cli missing', M, { message: '残らない' }, 503));
  await cli.missing(() => begin('cli missing for a new conversation', 'project', 'x', 503));
  cli.next('');
  await post('empty reply', M, { message: '空の返答' });
  await kit.request('NUL in the message', { method: 'POST', path: M, raw: '{"message":"a\\u0000b"}', status: 500 });
  cli.next('{"content":"a\\u0000b"}');
  await post('NUL in the reply', M, { message: '発言だけ残る' }, 500);
  await kit.request('lone surrogate in the message', { method: 'POST', path: M, raw: '{"message":"a\\ud83db"}', status: 500 });

  // ── Anatomia の失敗は「未設定」と言わない ──
  cli.says('続き', []);
  const L = json(await get('layout conversation', `?target_kind=layout&target_id=${home.id}`)).conversation.id;
  for (const [label, respond] of [['500', (res) => replyJson(res, 500, {})], ['404', (res) => replyJson(res, 404, {})], ['bad payload', (res) => replyJson(res, 200, { views: 1 })],
    ['null view', (res) => replyJson(res, 200, { views: [null] })], ['reset', (res) => res.destroy()], ['empty', (res) => replyJson(res, 200, { views: [] })]]) {
    state.respond = respond;
    await post(`anatomia ${label}`, `${C}/${L}/messages`, { message: label });
  }
  state.respond = (res) => replyJson(res, 200, VIEWS);
  await kit.seed('PATCH', A.P, { anatomia_repo: 'org/repo.name' });
  await post('anatomia repo set', `${C}/${L}/messages`, { message: '連携あり' });
  for (const kind of ['domain', 'object', 'transition']) {
    const id = { domain: core.id, object: start, transition: labeled.id }[kind];
    await begin(`linked ${kind}`, kind, id);
  }
  await begin('linked domain not in the catalog', 'domain', gone.id);
  await begin('linked project', 'project', A.id);
  await begin('linked transition from a screen without widgets', 'transition', plain.id);
  for (const [label, respond] of [['500', (res) => replyJson(res, 500, {})], ['null view', (res) => replyJson(res, 200, { views: [null] })], ['reset', (res) => res.destroy()]]) {
    state.respond = respond;
    await post(`unavailable ${label}`, `${C}/${L}/messages`, { message: label });
  }
  state.respond = (res) => replyJson(res, 200, VIEWS);

  // ── 適用 ──
  const first = project.assistantId;
  const applyTo = (label, mid, indices, status = 200, base = M) => post(`apply ${label}`, `${base}/${mid}/apply`, { indices }, status);
  await post('apply bad body', `${M}/${first}/apply`, { indices: [] }, 400);
  await post('apply bad indices', `${M}/${first}/apply`, { indices: [-1, 1.5, '0'] }, 400);
  await post('apply too many', `${M}/${first}/apply`, { indices: Array(51).fill(0) }, 400);
  await applyTo('unknown message', ULID0, [0], 404);
  await applyTo('unknown conversation', first, [0], 404, `${C}/${ULID0}/messages`);
  await applyTo('message of another conversation', object.assistantId, [0], 404);
  await applyTo('user message', project.userId, [0], 400);
  await applyTo('duplicated index', first, [0, 0]);
  await applyTo('again with others', first, [0, 1, 2]);
  await applyTo('all applied', first, [2, 1, 0]);
  await applyTo('stops at an unknown kind', first, [3, 4, 5], 207);
  await applyTo('out of range', first, [99], 207);
  await applyTo('far out of range', first, [1e20], 207);
  await get('history after apply', `?target_kind=project&target_id=${A.id}`);

  // 1 件ずつの提案。どれも LLM が返しうる形で、型が違うものは Node 版の失敗の文言まで同じにする
  const spec = (extra) => ({ kind: 'spec', title: '要件', ...extra });
  const move = (extra) => ({ kind: 'transition', from_layout_id: home.id, to_layout_id: settings.id, trigger: 'tap', ...extra });
  const item = (extra) => ({ kind: 'object', layout_id: home.id, widget: 'button', label: 'ボタン', ...extra });
  const cases = {
    'spec to the project': spec({ target: { kind: 'project', id: A.id } }), 'spec to a domain': spec({ target: { kind: 'domain', id: core.id } }),
    'spec to a placement': spec({ target: { kind: 'object', id: start } }), 'spec to a transition': spec({ target: { kind: 'transition', id: labeled.id } }),
    'spec to another project': spec({ target: { kind: 'project', id: B.id } }), 'spec to another domain': spec({ target: { kind: 'domain', id: otherDomain.id } }),
    'spec to another layout': spec({ target: { kind: 'layout', id: otherLayout.id } }), 'spec to a deleted layout': spec({ target: { kind: 'layout', id: deleted.id } }),
    'spec to another placement': spec({ target: { kind: 'object', id: otherPlacement } }), 'spec to a missing transition': spec({ target: { kind: 'transition', id: ULID0 } }),
    'spec to an unknown kind': spec({ target: { kind: 'scene', id: home.id } }), 'spec to a numeric id': spec({ target: { kind: 'domain', id: 5 } }),
    'spec to a numeric kind': spec({ target: { kind: 1, id: core.id } }), 'spec with an empty target': spec({ target: { kind: 'domain', id: '' } }),
    'spec with a text target': spec({ target: 'home' }), 'spec without a title': spec({ title: '  ' }), 'spec with a null title': spec({ title: null }),
    'spec with a numeric title': spec({ title: 5 }), 'spec with a long title': spec({ title: `${'あ'.repeat(199)}😀` }),
    'spec with a bad priority': spec({ priority: 'high' }), 'spec with a bad category': spec({ category: '' }), 'spec with nulls': spec({ priority: null, category: null, description: null, acceptance: null }),
    'spec with an object description': spec({ description: { b: 1, a: ['x'] } }), 'spec with a list description': spec({ description: ['a"b', null, 1, ['c\\']] }),
    'spec with a numeric description': spec({ description: 1.50 }), 'spec with a text acceptance (the spec stays)': spec({ title: '残る', acceptance: '文' }),
    'spec with a long acceptance': spec({ acceptance: ['い'.repeat(2001)] }),
    transition: move({ condition: 'c1' }), 'transition again': move({ condition: 'c1' }), 'transition with a bad trigger': move({ trigger: 'swipe', condition: 'c2' }),
    'transition with a list trigger': move({ trigger: ['tap'], condition: 'c3' }), 'transition with an event': move({ trigger: 'event:x.y', condition: 'c4', label: 'ラベル' }),
    'transition with nulls': move({ trigger: null, condition: null, label: null }), 'transition with a numeric condition': move({ condition: 1 }),
    'transition with a list condition': move({ condition: ['a', 'b'] }), 'transition with a long condition': move({ condition: 'x'.repeat(501) }), 'transition with an object label': move({ condition: 'c5', label: { a: 1 } }),
    'transition from another project': move({ from_layout_id: otherLayout.id }), 'transition to another project': move({ to_layout_id: otherLayout.id }),
    'transition without ids': { kind: 'transition' }, 'transition to a deleted layout': move({ to_layout_id: deleted.id }),
    'transition from a missing placement': move({ source_object_id: ULID0 }), 'transition from another placement': move({ source_object_id: otherPlacement }),
    'transition from a numeric placement': move({ source_object_id: 7 }), 'transition from an empty placement': move({ source_object_id: '', condition: 'c6' }),
    'object on another layout': item({ layout_id: otherLayout.id }), 'object on a deleted layout': item({ layout_id: deleted.id }), 'object without a layout': item({ layout_id: undefined }),
    'object with only a layout': { kind: 'object', layout_id: home.id }, 'object with a blank label': item({ label: '  ' }), 'object with a numeric label': item({ label: 3 }),
    'object with a numeric widget': item({ label: '', widget: 4 }), 'object with a list widget': item({ label: null, widget: ['a', 'b'], action: { x: 1 } }), 'object with a long label': item({ label: 'う'.repeat(201) }),
    'already marked by the model': spec({ applied: true }), 'applied is not a boolean': spec({ applied: 'yes' }),
  };
  const names = Object.keys(cases);
  for (let at = 0; at < names.length; at += 20) {
    const chunk = names.slice(at, at + 20);
    cli.says('まとめて', chunk.map((name) => cases[name]));
    const mid = json(await post(`cases ${at}`, M, { message: `形 ${at}` })).assistantId;
    // 失敗したかどうかは応答の failed で決まる。期待する状態は名前ごとに下の一覧で固定する
    for (const [index, name] of chunk.entries()) await applyTo(name, mid, [index], FAILS.has(name) ? 207 : 200);
  }
  // 一部だけ成功して止まる: 反映済みの印は成功した分だけに付く
  cli.says('途中で止まる', [spec({ title: '入る' }), spec({ title: '' }), spec({ title: '入らない' })]);
  const partial = json(await post('partial', M, { message: '途中' })).assistantId;
  await applyTo('partial', partial, [0, 1, 2], 207);
  await applyTo('partial again', partial, [2, 0]);
  // UI ドメインの無い project では作る
  cli.says('部品', [{ kind: 'object', layout_id: null, widget: 'tab', label: 'x' }]);
  const E = await seedProject(kit, '空');
  const screen = await E.layout({ name: '画面' });
  cli.says('部品', [{ kind: 'object', layout_id: screen.id, widget: 'tab', label: 'x' }]);
  const empty = json(await post('empty project', `${E.P}/conversations`, { target_kind: 'project', target_id: 'x', message: '作って' }));
  await applyTo('creates the UI domain', empty.assistantId, [0], 200, `${E.P}/conversations/${empty.conversation.id}/messages`);

  // 対象が消えた会話は続けられない。履歴は読める
  await kit.seed('DELETE', `${A.P}/transitions/${labeled.id}`);
  const lost = json(await get('conversation of a deleted target', `?target_kind=transition&target_id=${labeled.id}`)).conversation.id;
  await post('turn for a deleted target', `${C}/${lost}/messages`, { message: 'x' }, 404);
  await kit.request('unknown method', { method: 'DELETE', path: C, status: 404 });
  await finish(kit);
}

const FAILS = new Set(['spec to another project', 'spec to another domain', 'spec to another layout', 'spec to a deleted layout', 'spec to another placement', 'spec to a missing transition',
  'spec to an unknown kind', 'spec to a numeric id', 'spec to a numeric kind', 'spec without a title', 'spec with a null title', 'spec with a numeric title', 'spec with a bad priority', 'spec with a bad category',
  'spec with a text acceptance (the spec stays)', 'transition again', 'transition with a numeric condition', 'transition from another project', 'transition to another project', 'transition without ids',
  'transition to a deleted layout', 'transition from a missing placement', 'transition from another placement', 'transition from a numeric placement', 'transition from an empty placement',
  'object on another layout', 'object on a deleted layout', 'object without a layout', 'object with a numeric label', 'object with a numeric widget']);

async function proposals(kit) {
  const { cli, state } = kit.setup;
  const A = await seedProject(kit, '候補');
  const D = `${A.P}/domain-proposals`;
  const get = (label, status = 200, query = '') => kit.request(label, { method: 'GET', path: `${D}${query}`, status });
  const post = (label, body, status = 200, path = D) => kit.request(label, { method: 'POST', path, body, status });
  const run = (label, status = 200, includeAnatomia = false) => post(label, { includeAnatomia }, status);

  await get('empty material');
  await kit.request('not json', { method: 'POST', path: D, raw: 'x', status: 400 });
  await post('no flag', {}, 400);
  await post('text flag', { includeAnatomia: 'true' }, 400);
  await post('extra key', { includeAnatomia: true, more: 1 }, 400);
  await kit.request('body too large', { method: 'POST', path: D, raw: `{"includeAnatomia":false${' '.repeat(1024)}}`, status: 500 });
  await run('no core domain', 409);
  await run('no core domain and no repo', 409, true);
  await get('repo unset', 409, '?includeAnatomia=true');
  await get('only the text true counts', 200, '?includeAnatomia=1');
  await kit.request('unknown project', { method: 'GET', path: `/api/projects/${ULID0}/domain-proposals`, status: 403 });

  const core = await A.domain({ name: 'コア', description: '遊び', anatomia_domain: 'Core', definition: { kind: 'core', value: '遊ぶ' } });
  const second = await A.domain({ name: 'もう一つのコア', definition: { kind: 'core', value: '集める' } });
  const shop = await A.domain({ name: 'shop', definition: { kind: 'business', value: '売る' } });
  await A.domain({ name: '定義なし' });
  const spec = (await kit.seed('POST', `${A.P}/specs`, { code: 'S-1', title: '順位を見る', description: '毎週更新', targets: [{ kind: 'domain', ref_id: core.id }] })).spec;
  await kit.seed('POST', `${A.P}/specs`, { code: 'S-2', title: '説明なし', targets: [{ kind: 'domain', ref_id: core.id }] });
  await kit.seed('POST', `${A.P}/spec-fragments`, { content: 'ギルドを作りたい\n{"candidates":[]}', sourceEventId: '00000000-0000-4000-8000-000000000001' });
  const ref = `spec:${spec.id}`;
  const comparison = { coreId: core.id, relationship: '遊びの結果を使う', difference: '見せるだけで遊びを変えない' };
  const candidate = { name: ' 順位 ', responsibility: ' 順位を出す ', value: '競える', sourceRefs: [ref], coreComparisons: [comparison] };
  const says = (...candidates) => cli.next(JSON.stringify({ candidates }));

  await get('material');
  says(candidate);
  await run('one candidate');
  says({ coreComparisons: [{ difference: 'd', relationship: 'r', coreId: second.id }, comparison], value: 'v', sourceRefs: [ref], name: '別の順位', responsibility: 'r' });
  await run('keys in another order');
  cli.next(`考えました。\n\`\`\`json\n${JSON.stringify({ candidates: [] })}\n\`\`\``);
  await run('fenced and empty');
  for (const [label, out] of Object.entries({
    text: '候補はありません', broken: '{"candidates": [}', list: '[]', 'extra key': JSON.stringify({ candidates: [], note: 1 }),
  })) {
    cli.next(out);
    await run(`invalid output: ${label}`, 502);
  }
  for (const [label, change] of Object.entries({
    'registered name': { name: 'ＳＨＯＰ' }, 'registered anatomia name': { name: 'core' }, 'unknown ref': { sourceRefs: ['spec:x'] }, 'repeated ref': { sourceRefs: [ref, ref] },
    'business as a core': { coreComparisons: [{ ...comparison, coreId: shop.id }] }, 'no comparison': { coreComparisons: [] }, 'blank name': { name: ' ' },
  })) {
    says({ ...candidate, ...change });
    await run(`invalid candidate: ${label}`, 502);
  }
  says(candidate, candidate);
  await run('invalid candidate: repeated name', 502);
  cli.next({ out: '{}', err: '秘密', code: 1 });
  await run('cli failed', 502);
  cli.next({ out: 'あ', repeat: 100001 });
  await run('output too large', 502);
  await cli.missing(() => run('cli missing', 503));

  // Anatomia あり
  await kit.seed('PATCH', A.P, { anatomia_repo: 'org/repo' });
  await get('material with anatomia', 200, '?includeAnatomia=true');
  await get('material without anatomia', 200, '?includeAnatomia=false');
  says({ ...candidate, sourceRefs: ['anatomia:ranking', ref] });
  await run('candidate from anatomia', 200, true);
  await run('the anatomia ref is unknown without it', 502, false);
  for (const [label, respond, status] of [['500', (res) => replyJson(res, 500, {}), 502], ['404', (res) => replyJson(res, 404, {}), 404], ['bad payload', (res) => replyJson(res, 200, []), 502],
    ['null view', (res) => replyJson(res, 200, { views: [null] }), 500]]) {
    state.respond = respond;
    await get(`anatomia ${label}`, status, '?includeAnatomia=true');
    await run(`propose with anatomia ${label}`, status, true);
  }
  state.respond = (res) => replyJson(res, 200, VIEWS);

  // 同時は project ごとに 1 本
  cli.next({ out: JSON.stringify({ candidates: [candidate] }), wait: true });
  const slow = run('slow');
  await kit.until('the writer started', () => cli.started());
  await kit.request('busy', { method: 'POST', path: D, body: { includeAnatomia: false }, status: 429 });
  await kit.request('busy after the body check', { method: 'POST', path: D, body: {}, status: 400 });
  await kit.request('reading while busy', { method: 'GET', path: D, status: 200 });
  cli.release();
  await slow;
  says(candidate);
  await run('after the slow one');

  // 材料の上限
  await kit.db.query("UPDATE domains SET description = repeat('あ', 180000) WHERE id = $1", [shop.id]);
  await run('material too large', 413);
  await kit.db.query("UPDATE domains SET description = NULL WHERE id = $1", [shop.id]);
  const big = await seedProject(kit, '多すぎる');
  await kit.db.query("INSERT INTO specs (id, project_id, code, title, created_by) SELECT 'x' || n, $1, 'X-' || n, 't', 'u' FROM generate_series(1, 501) n", [big.id]);
  await kit.request('too many specs', { method: 'GET', path: `${big.P}/domain-proposals`, status: 413 });
  await kit.db.query('DELETE FROM specs WHERE project_id = $1', [big.id]);
  await kit.db.query('UPDATE projects SET deleted_at = now() WHERE id = $1', [big.id]);
  await kit.request('deleted project', { method: 'GET', path: `${big.P}/domain-proposals`, status: 404 });
  await kit.request('deleted project propose', { method: 'POST', path: `${big.P}/domain-proposals`, body: {}, status: 404 });
  await finish(kit);
}

async function multiUser(kit) {
  const { cli } = kit.setup;
  const bearer = async (...args) => ({ authorization: `Bearer ${await kit.cernere.token(...args)}` });
  const people = { 'no token': {}, 'not a member': await bearer('outsider'), viewer: await bearer('viewer', { displayName: '見る人' }), designer: await bearer('designer'), planner: await bearer('planner'),
    owner: await bearer('owner', { displayName: 'オーナー' }) };
  kit.seedHeaders = people.owner;
  const A = await seedProject(kit, '複数人');
  const B = await seedProject(kit, '別の');
  for (const role of ['viewer', 'designer', 'planner']) await kit.seed('POST', `${A.P}/members`, { user_id: role, role });
  const core = await A.domain({ name: 'コア', definition: { kind: 'core', value: '遊ぶ' } });
  cli.says('返答', [{ kind: 'spec', title: '要件', target: { kind: 'domain', id: core.id } }]);
  const send = (label, who, method, path, status, body) => kit.request(`${who}: ${label}`, { method, path, body, status, headers: people[who] });
  const target = { target_kind: 'domain', target_id: core.id, message: '相談' };
  const C = `${A.P}/conversations`, D = `${A.P}/domain-proposals`;
  const made = JSON.parse((await send('start', 'planner', 'POST', C, 201, target)).body);
  const M = `${C}/${made.conversation.id}/messages`;
  const query = `${C}?target_kind=domain&target_id=${core.id}`;
  for (const [who, status, readStatus] of [['no token', 401, 401], ['not a member', 403, 403], ['viewer', 403, 200], ['designer', 403, 200]]) {
    await send('read', who, 'GET', query, readStatus);
    await send('start', who, 'POST', C, status, target);
    await send('turn', who, 'POST', M, status, { message: 'x' });
    await send('apply', who, 'POST', `${M}/${made.assistantId}/apply`, status, { indices: [0] });
    await send('material', who, 'GET', D, status);
    await send('propose', who, 'POST', D, status, { includeAnatomia: false });
    await send('role before the body', who, 'POST', C, status, []);
  }
  await send('turn', 'owner', 'POST', M, 201, { message: '続き' });
  await send('apply', 'planner', 'POST', `${M}/${made.assistantId}/apply`, 200, { indices: [0] });
  await send('apply in another project', 'owner', 'POST', `${B.P}/conversations/${made.conversation.id}/messages/${made.assistantId}/apply`, 404, { indices: [0] });
  await send('planner is not in the other project', 'planner', 'GET', `${B.P}/domain-proposals`, 403);
  cli.next('{"candidates":[]}');
  await send('propose', 'planner', 'POST', D, 200, { includeAnatomia: false });
  await finish(kit);
}

async function unconfigured(kit) {
  const { cli } = kit.setup;
  const A = await seedProject(kit, '未設定');
  await A.domain({ name: 'コア', anatomia_domain: 'Core', definition: { kind: 'core', value: '遊ぶ' } });
  await kit.seed('PATCH', A.P, { anatomia_repo: 'org/repo' });
  const { rows: [core] } = await kit.db.query('SELECT id FROM domains WHERE project_id = $1', [A.id]);
  cli.says('返答', []);
  await kit.request('anatomia is not configured', { method: 'POST', path: `${A.P}/conversations`, status: 201, body: { target_kind: 'domain', target_id: core.id, message: '相談' } });
  await kit.request('material', { method: 'GET', path: `${A.P}/domain-proposals?includeAnatomia=true`, status: 503 });
  await kit.request('propose', { method: 'POST', path: `${A.P}/domain-proposals`, status: 503, body: { includeAnatomia: true } });
  assert.equal(kit.setup.upstream.requests.length, 0);
  await finish(kit);
}

export default [
  { name: '06-conversations', setup: setup(), run: conversations },
  { name: '06-domain-proposals', setup: setup(), run: proposals },
  { name: '06-multi-user', multiUser: true, setup: setup(), run: multiUser },
  { name: '06-unconfigured', setup: setup({ anatomia: false }), run: unconfigured },
];
