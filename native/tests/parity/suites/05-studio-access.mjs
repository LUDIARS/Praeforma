// 要件定義モード (Studio) と Anatomia の根拠: 接続先が無いときと、複数人モードの role。
import assert from 'node:assert/strict';
import { dumpGraph, repo, seedProject, seedProposal, TOKEN, withAnatomia } from './05-studio/shared.mjs';

export default [
  {
    // claude が無い・Anatomia が未設定
    name: '05-studio-unconfigured',
    async run(kit) {
      const p = await seedProject(kit);
      const proposal = await seedProposal(kit, p.P, 'battle');
      const target = { target_kind: 'domain', target_id: p.domain.id };
      const post = (label, path, status, body) => kit.request(label, { method: 'POST', path: `${p.P}${path}`, status, body });
      await post('ingest', '/studio/ingest', 503, { material: 'x' });
      await post('suggest', '/studio/suggest', 503, target);
      await post('link without a repo', '/studio/anatomia-link', 409, target);
      await repo(kit, p, 'org/game');
      await post('link', '/studio/anatomia-link', 503, target);
      await post('evidence', `/ux-design/scenarios/${proposal.scenario}/proposals/${proposal.id}/anatomia-evidence`, 503, { expectedProposalRevision: 3, query: 'x' });
      await kit.request('graph', { method: 'GET', path: `${p.S}/graph?target_kind=domain&target_id=${p.domain.id}`, status: 200 });
      await dumpGraph(kit);
    },
  },
  {
    name: '05-studio-multi-user',
    multiUser: true,
    setup: withAnatomia,
    async run(kit) {
      const bearer = async (name) => ({ authorization: `Bearer ${await kit.cernere.token(`user-${name}`, { displayName: name })}` });
      kit.seedHeaders = await bearer('owner');
      const p = await seedProject(kit);
      const proposal = await seedProposal(kit, p.P, 'battle');
      await repo(kit, p, 'org/game');
      const roles = ['planner', 'designer', 'programmer', 'reviewer', 'viewer'];
      for (const role of roles) await kit.seed('POST', `${p.P}/members`, { user_id: `user-${role}`, role });
      const target = { target_kind: 'domain', target_id: p.domain.id };
      const nodes = {};
      const people = [['no token', null], ['outsider', await bearer('outsider')]];
      for (const role of ['owner', ...roles]) people.push([role, await bearer(role)]);
      for (const [who, headers] of people) {
        const status = (allowed, ok) => (headers === null ? 401 : allowed.includes(who) ? ok : 403);
        const edit = ['owner', 'planner'], review = ['owner', 'planner', 'reviewer'];
        const call = (method, path, allowed, ok, body) => kit.request(`${who} ${method} ${path.split('/').slice(1, 3).join('/')}`,
          { method, path: `${p.P}${path}`, status: status(allowed, ok), body, headers: headers ?? {} });
        await call('POST', '/studio/ingest', edit, 200, { material: 'x' });
        await call('POST', '/studio/suggest', edit, 200, target);
        await call('POST', '/studio/anatomia-link', edit, 200, target);
        await call('GET', `/studio/graph?target_kind=domain&target_id=${p.domain.id}`, ['owner', ...roles], 200);
        const added = await call('POST', '/studio/graph/nodes', edit, 201, { ...target, label: `${who} の節`, node_key: who });
        nodes[who] = added.status === 201 ? JSON.parse(added.body).node.id : 'gone';
        await call('PATCH', `/studio/graph/nodes/${nodes[who]}`, edit, 200, { status: 'candidate' });
        await call('POST', '/studio/graph/edges', edit, 201, { ...target, from_node: nodes[who], to_node: nodes[who] });
        await call('DELETE', '/studio/graph/edges/gone', edit, 200);
        await call('DELETE', `/studio/graph/nodes/${nodes[who]}`, edit, 200);
        // 本文の形より先に role を見る
        await call('POST', '/studio/graph/nodes', edit, 400, {});
        await call('POST', `/ux-design/scenarios/${proposal.scenario}/proposals/${proposal.id}/anatomia-evidence`, review, 201,
          { expectedProposalRevision: 3, query: { owner: 'battle', planner: 'shop', reviewer: 'home' }[who] ?? 'x' });
      }
      assert.ok(kit.setup.anatomia.requests.every((request) => request.headers.authorization === `Bearer ${TOKEN}`));
      kit.record('anatomia requests', kit.setup.anatomia.requests);
      await dumpGraph(kit);
    },
  },
];
