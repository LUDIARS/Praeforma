// 複数の書き込みが 1 つにまとまっていること: 途中で失敗したら前の行が全部残る、同じ版の同時の更新は 1 つだけ通る、同時の差し替えが混ざらない。
import assert from 'node:assert/strict';
import { send } from '../lib.mjs';

const NUL = 'a\u0000b';	// Postgres が受けない値。1 件目を書いた後に失敗させる
const LATE = 3_000_000_000;	// integer の列に入らない
const ROUNDS = 10;
const RIVALS = 6;

async function run(kit) {
  const project = (await kit.seed('POST', '/api/projects', { name: '一つに', org_id: 'org' })).project;
  const P = `/api/projects/${project.id}`;
  const domain = (await kit.seed('POST', `${P}/domains`, { name: 'Core' })).domain;
  const objects = [];
  for (const label of ['A', 'B', 'C']) objects.push((await kit.seed('POST', `${P}/objects`, { domain_id: domain.id, label })).object);
  const [a, b, c] = objects;
  const layout = (await kit.seed('POST', `${P}/layouts`, { name: '画面' })).layout;
  const onDomain = { kind: 'domain', ref_id: domain.id };
  const spec = (await kit.seed('POST', `${P}/specs`, { code: 'S-1', title: '仕様', targets: [onDomain], acceptance: [{ text: '前 1' }, { text: '前 2' }] })).spec;
  const other = (await kit.seed('POST', `${P}/specs`, { code: 'S-2', title: '別', targets: [onDomain] })).spec;
  await kit.seed('PUT', `${P}/specs/${other.id}/acceptance`, { items: [{ id: 'acc-other', text: '別の条件' }] });
  const S = `${P}/specs/${spec.id}`;

  const put = (label, path, body, status) => kit.request(label, { method: 'PUT', path, body, status });
  const post = (label, path, body, status) => kit.request(label, { method: 'POST', path, body, status });
  const tables = {
    attrs: 'SELECT object_id, key, value FROM object_attrs ORDER BY object_id, key',
    targets: 'SELECT spec_id, kind, ref_id FROM spec_targets ORDER BY spec_id, kind, ref_id',
    acceptance: 'SELECT spec_id, ordinal, text FROM spec_acceptance ORDER BY spec_id, ordinal, text',
    specs: 'SELECT code, title, version FROM specs ORDER BY code',
    placements: 'SELECT id, object_id, position, ordinal FROM layout_objects ORDER BY id',
    results: 'SELECT acceptance_id, status, error_message FROM acceptance_results ORDER BY acceptance_id',
  };
  const read = async (table) => (await kit.db.query(tables[table])).rows;
  /** 断られる要求の前と後で、表が同じこと。 */
  const refused = async (table, step) => {
    const before = await read(table);
    assert.ok(before.length > 0, `${table} has rows to lose`);
    await step();
    assert.deepEqual(await read(table), before, `${table} is unchanged (${kit.mode})`);
  };

  // 属性
  await put('attrs', `${P}/objects/${a.id}/attrs`, { attrs: [{ key: 'hp', value: 10 }, { key: 'mp', value: 5 }] }, 200);
  for (const [label, attrs, status] of [
    ['fails on the second', [{ key: 'hp', value: 1 }, { key: NUL, value: 2 }], 400],
    ['null value', [{ key: 'hp', value: 1 }, { key: 'mp', value: null }], 400],
    ['no value', [{ key: 'hp' }], 400],
    ['same key twice', [{ key: 'hp', value: 1 }, { key: 'hp', value: 2 }], 400],
  ]) await refused('attrs', () => put(`attrs ${label}`, `${P}/objects/${a.id}/attrs`, { attrs }, status));

  // 仕様の対象
  for (const [label, targets, status] of [
    ['fails on the second', [{ kind: 'object', ref_id: a.id }, { kind: 'object', ref_id: NUL }], 400],
    ['same target twice', [onDomain, onDomain], 400],
  ]) await refused('targets', () => put(`targets ${label}`, `${S}/targets`, { targets }, status));

  // 受け入れ条件
  for (const [label, items, status] of [
    ['fails on the second', [{ text: '新' }, { text: NUL }], 400],
    ['same id twice', [{ id: 'x', text: '新' }, { id: 'x', text: '新 2' }], 400],
    ['id of another spec', [{ text: '新' }, { id: 'acc-other', text: '横取り' }], 409],
    ['no expression', [{ text: '新', level: 'event' }], 400],
  ]) await refused('acceptance', () => put(`acceptance ${label}`, `${S}/acceptance`, { items }, status));

  // 仕様の登録
  for (const [label, extra, status] of [
    ['fails on the acceptance', { acceptance: [{ text: '条件' }, { text: NUL }] }, 400],
    ['same target twice', { targets: [onDomain, onDomain] }, 400],
    ['no expression', { acceptance: [{ text: '条件', level: 'assertion' }] }, 400],
  ]) await refused('specs', () => post(`spec ${label}`, `${P}/specs`, { code: 'S-3', title: '半端', targets: [onDomain], ...extra }, status));
  await post('spec with the same code after the failures', `${P}/specs`, { code: 'S-3', title: '登録できる', targets: [onDomain] }, 201);

  // 配置
  const L = `${P}/layouts/${layout.id}/objects`;
  const placed = JSON.parse((await put('placements', L, { items: [{ object_id: a.id, ordinal: 0 }, { object_id: b.id, ordinal: 1 }] }, 200)).body).layout_objects;
  const keepA = { id: placed[0].id, object_id: a.id, position: [9, 9, 9] };
  for (const [label, items, status] of [
    ['fails on the second', [keepA, { object_id: c.id, ordinal: LATE }], 400],
    ['same new object twice', [keepA, { object_id: c.id }, { object_id: c.id }], 400],
    ['new one of a kept object', [keepA, { object_id: a.id }], 400],
  ]) await refused('placements', () => put(`placements ${label}`, L, { items }, status));
  // 消す配置と同じ物は、同じ要求で置き直せる
  await put('placements put back', L, { items: [keepA, { object_id: b.id, ordinal: 1 }] }, 200);

  // 受け入れの結果
  const items = JSON.parse((await kit.request('spec read', { method: 'GET', path: S, status: 200 })).body).acceptance;
  const run = JSON.parse((await post('run', `${P}/acceptance/runs`, { layout_id: layout.id, platform: 'web' }, 201)).body).run;
  const R = `${P}/acceptance/runs/${run.id}/results`;
  await post('results', R, { results: items.map((i) => ({ acceptance_id: i.id, status: 'pass' })) }, 200);
  const failed = (extra) => items.map((i, n) => ({ acceptance_id: i.id, status: 'fail', ...(n === 1 ? extra : {}) }));
  await refused('results', () => post('results fails on the second', R, { results: failed({ error_message: NUL }) }, 400));
  await refused('results', () => post('results same condition twice', R, { results: [...failed({}), failed({})[0]] }, 400));

  // 同じ版を読んだ人たちが同時に保存する。応答の順は決まらないので、記録せずに数だけを見る
  const rivals = (method, path, body) => Promise.all(Array.from({ length: RIVALS }, (_, i) => send(kit.targetPort, method, path, kit.defaultHeaders, JSON.stringify(body(i)))));
  const home = (await kit.seed('POST', `${P}/layouts`, { name: '次' })).layout;
  const transition = (await kit.seed('POST', `${P}/transitions`, { from_layout_id: layout.id, to_layout_id: home.id })).transition;
  for (const [path, version] of [[S, 'prev_version'], [`${P}/transitions/${transition.id}`, 'version']]) {
    for (let round = 1; round <= ROUNDS; round += 1) {
      const answers = await rivals('PATCH', path, (i) => (version === 'version' ? { version: round, label: `${i}` } : { prev_version: round, title: `${i}` }));
      assert.deepEqual(answers.map((r) => r.status).sort(), [200, ...Array(RIVALS - 1).fill(409)], `${path} round ${round} (${kit.mode})`);
    }
  }

  // 同時の差し替えは、どれか 1 つの中身だけが残る
  for (let round = 0; round < ROUNDS; round += 1) {
    for (const [path, body, sql, id] of [
      [`${P}/specs/${other.id}/acceptance`, (i) => ({ items: [{ text: `${i}` }, { text: `${i}` }] }), 'SELECT text AS v FROM spec_acceptance WHERE spec_id = $1', other.id],
      [`${P}/specs/${other.id}/targets`, (i) => ({ targets: [{ kind: 'object', ref_id: `${i}-a` }, { kind: 'object', ref_id: `${i}-b` }] }), "SELECT split_part(ref_id, '-', 1) AS v FROM spec_targets WHERE spec_id = $1", other.id],
      [`${P}/objects/${b.id}/attrs`, (i) => ({ attrs: [{ key: 'x', value: i }, { key: 'y', value: i }] }), 'SELECT value AS v FROM object_attrs WHERE object_id = $1', b.id],
    ]) {
      const answers = await rivals('PUT', path, body);
      assert.deepEqual(answers.map((r) => r.status), Array(RIVALS).fill(200), `${path} (${kit.mode})`);
      const { rows } = await kit.db.query(sql, [id]);
      assert.equal(rows.length, 2, `${path} keeps one set (${kit.mode})`);
      assert.equal(rows[0].v, rows[1].v, `${path} is not mixed (${kit.mode})`);
    }
  }
}

export default { name: '12-atomic-writes', run };
