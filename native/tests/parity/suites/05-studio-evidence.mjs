// UX の境界の候補に付ける Anatomia の根拠 (POST …/proposals/:id/anatomia-evidence)。
import { dumpGraph, repo, seedProject, seedProposal, withAnatomia } from './05-studio/shared.mjs';

async function evidence(kit) {
  const p = await seedProject(kit), other = await seedProject(kit, '別');
  const battle = await seedProposal(kit, p.P, 'battle'), odd = await seedProposal(kit, p.P, '店/会計 &'), foreign = await seedProposal(kit, other.P, 'battle');
  const post = (label, status, proposal = battle, body = { expectedProposalRevision: 3, query: ' battle shop ' }) => kit.request(`evidence ${label}`, { method: 'POST',
    path: `${p.P}/ux-design/scenarios/${proposal.scenario}/proposals/${proposal.id}/anatomia-evidence`, status, body });
  await post('without a repo', 409);
  await repo(kit, p, 'org/game');
  await post('recorded', 201);
  await post('the same graph', 409);
  await post('another query', 201, battle, { expectedProposalRevision: 3, query: 'home' });
  await post('nothing found', 201, odd, { expectedProposalRevision: 3, query: '無い' });
  kit.setup.anatomia.state.version = 2;
  await post('a changed graph', 201);
  await post('old revision', 409, battle, { expectedProposalRevision: 2, query: 'x' });
  await post('foreign scenario', 404, foreign);
  await post('foreign proposal', 404, { scenario: battle.scenario, id: odd.id });
  for (const [label, body] of [['null', null], ['empty', {}], ['blank', { expectedProposalRevision: 0, query: '  ' }], ['extra', { expectedProposalRevision: 3, query: 'x', more: 1 }],
    ['long', { expectedProposalRevision: 1.5, query: 'x'.repeat(8001) }]]) await post(`invalid ${label}`, 400, battle, body);
  await post('invalid body of a missing scenario', 404, { scenario: 'gone', id: 'gone' }, {});
  for (const name of ['missing', 'broken', 'cut', 'shape', 'html', 'no-domain-view', 'no-domain-organization', 'bad-domain-organization']) {
    await repo(kit, p, name);
    await post(`upstream ${name}`, 502);
  }
  await repo(kit, p, '../secret');
  await post('a repo of another shape', 400);
  await repo(kit, p, 'headless');
  await post('without a knowledge head', 201, battle, { expectedProposalRevision: 3, query: 'x' });
  await kit.request('workspace', { method: 'GET', path: `${p.P}/ux-design/scenarios/${battle.scenario}/workspace`, status: 200 });
  kit.record('anatomia requests', kit.setup.anatomia.requests);
  await dumpGraph(kit);
}

export default { name: '05-studio-evidence', setup: withAnatomia, run: evidence };
