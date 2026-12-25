// 要件定義モード (Studio): Anatomia から取り込む関連処理のグラフと、手での調整。
import { dumpGraph, repo, seedProject, withAnatomia } from './05-studio/shared.mjs';

async function graphs(kit) {
  const p = await seedProject(kit), other = await seedProject(kit, '別');
  const domain = { target_kind: 'domain', target_id: p.domain.id };
  const link = (label, status, body = domain) => kit.request(`link ${label}`, { method: 'POST', path: `${p.S}/anatomia-link`, status, body });
  const view = (label, kind, id, status = 200) => kit.request(`graph ${label}`, { method: 'GET', path: `${p.S}/graph?target_kind=${kind}&target_id=${id}`, status });

  await link('without a repo', 409);
  await repo(kit, p, 'org/game');
  await view('before the first link', 'domain', p.domain.id);
  await link('domain', 200);
  await link('domain with a query', 200, { ...domain, query: 'SHOP 店 a' });
  await link('domain with an empty query', 200, { ...domain, query: '' });
  await link('mapped domain', 200, { target_kind: 'domain', target_id: p.linked.id });
  await link('scene', 200, { target_kind: 'scene', target_id: p.home.id });
  await link('scene without matches', 200, { target_kind: 'scene', target_id: p.shop.id, query: '!!' });
  await link('transition', 200, { target_kind: 'transition', target_id: p.transitions[2].id });
  await link('transition by its origin', 200, { target_kind: 'transition', target_id: p.transitions[0].id });

  // 人が除外した節は、取り込み直しても除外のまま。名前と参照は新しくなる
  const { rows: [hit] } = await kit.db.query("SELECT id FROM code_graph_nodes WHERE target_id = $1 AND node_key LIKE '%#start'", [p.domain.id]);
  const patch = (label, id, status, body) => kit.request(`patch ${label}`, { method: 'PATCH', path: `${p.S}/graph/nodes/${id}`, status, body });
  await patch('dismiss', hit.id, 200, { status: 'dismissed', meta: { 理由: [1, { b: null, a: 1.5 }], 2: 'x', 1: 'y' } });
  await patch('label', hit.id, 200, { label: '改名', unknown: 1 });
  await patch('nothing', hit.id, 200, {});
  kit.setup.anatomia.state.version = 2;
  await link('domain again', 200);
  await view('domain', 'domain', p.domain.id);
  await view('scene', 'scene', p.home.id);
  await view('someone else\'s target', 'domain', other.domain.id);
  for (const [label, query] of Object.entries({ none: '', kind: '?target_kind=transition&target_id=x', layout: '?target_kind=layout&target_id=x', id: '?target_kind=domain&target_id=' }))
    await kit.request(`graph invalid ${label}`, { method: 'GET', path: `${p.S}/graph${query}`, status: 400 });
  await kit.request('graph first query wins', { method: 'GET', path: `${p.S}/graph?target_kind=domain&target_kind=scene&target_id=${p.domain.id}`, status: 200 });
  for (const [label, body, status = 400] of [['empty', {}], ['kind', { target_kind: 'x', target_id: 'y' }], ['query', { ...domain, query: 'x'.repeat(2001) }],
    ['missing target', { target_kind: 'scene', target_id: 'gone' }, 404], ['other project', { target_kind: 'domain', target_id: other.domain.id }, 404]]) await link(`invalid ${label}`, status, body);

  // 相手の失敗。どれも run に残る
  for (const name of ['missing', 'broken', 'cut', 'shape', 'html', 'no-domain-view', 'bad-domain-view']) {
    await repo(kit, p, name);
    await link(`upstream ${name}`, 502);
  }
  await view('after a failure', 'domain', p.domain.id);
  await repo(kit, p, 'moved');
  await link('upstream moved', 200, { target_kind: 'scene', target_id: p.home.id, query: 'battle' });
  await repo(kit, p, 'many');
  await link('over the limit', 200, { target_kind: 'scene', target_id: p.shop.id, query: 'battle' });
  await repo(kit, p, 'org/game');

  // 手で足す・消す
  const target = { target_kind: 'scene', target_id: p.home.id };
  const add = (label, status, body) => kit.request(`node ${label}`, { method: 'POST', path: `${p.S}/graph/nodes`, status, body });
  const manual = JSON.parse((await add('manual', 201, { ...target, label: '手で足した' })).body).node.id;
  const keyed = JSON.parse((await add('keyed', 201, { ...target, label: 'Z', node_key: 'k1', node_type: 'spec', x: 1 })).body).node.id;
  await add('same key', 409, { ...target, label: 'Z', node_key: 'k1' });
  await add('unknown target', 201, { target_kind: 'transition', target_id: '無い', label: 'L' });
  await add('NUL in the label', 400, { ...target, label: 'a\u0000b' });
  for (const [label, body] of [['empty', {}], ['label', { ...target, label: '' }], ['long', { ...target, label: 'x'.repeat(301) }], ['type', { ...target, label: 'x', node_type: 'x' }],
    ['key', { ...target, label: 'x', node_key: '' }]]) await add(`invalid ${label}`, 400, body);
  await patch('missing', 'gone', 404, { status: 'linked' });
  await patch('invalid', manual, 400, { status: 'x', label: '', meta: [] });
  await patch('null label', manual, 400, { label: null });
  const join = (label, status, body) => kit.request(`edge ${label}`, { method: 'POST', path: `${p.S}/graph/edges`, status, body });
  await join('default', 201, { ...target, from_node: manual, to_node: keyed });
  await join('again', 201, { ...target, from_node: manual, to_node: keyed });
  await join('relation', 201, { ...target, from_node: keyed, to_node: manual, relation: 'depends' });
  await join('missing node', 400, { ...target, from_node: manual, to_node: 'gone' });
  // 別の project の節と辺は、読めず、変えられず、つなげない
  const O = `${other.S}/graph`, ot = { target_kind: 'scene', target_id: other.home.id };
  const foreign = [];
  for (const label of ['他 1', '他 2']) foreign.push((await kit.seed('POST', `${O}/nodes`, { ...ot, label })).node.id);
  await kit.seed('POST', `${O}/edges`, { ...ot, from_node: foreign[0], to_node: foreign[1] });
  const { rows: [foreignEdge] } = await kit.db.query('SELECT id FROM code_graph_edges WHERE from_node = $1', [foreign[0]]);
  await patch('node of another project', foreign[0], 404, { label: '他から' });
  await join('node of another project', 400, { ...target, from_node: manual, to_node: foreign[0] });
  for (const path of [`nodes/${foreign[0]}`, `edges/${foreignEdge.id}`])
    await kit.request(`delete ${path.split('/')[0]} of another project`, { method: 'DELETE', path: `${p.S}/graph/${path}`, status: 200 });
  await kit.request('the other graph is untouched', { method: 'GET', path: `${O}?target_kind=scene&target_id=${other.home.id}`, status: 200 });
  await join('invalid', 400, { ...target, from_node: '', relation: 'x' });
  await view('with manual nodes', 'scene', p.home.id);
  const { rows: [edge] } = await kit.db.query("SELECT id FROM code_graph_edges WHERE source = 'manual' AND relation = 'depends'");
  const remove = (label, path) => kit.request(`delete ${label}`, { method: 'DELETE', path: `${p.S}/graph/${path}`, status: 200 });
  await remove('edge', `edges/${edge.id}`);
  await remove('missing edge', 'edges/gone');
  await remove('node with edges', `nodes/${manual}`);
  await remove('missing node', 'nodes/gone');
  kit.record('anatomia requests', kit.setup.anatomia.requests);
  await dumpGraph(kit);
}

export default { name: '05-studio-graph', setup: withAnatomia, run: graphs };
