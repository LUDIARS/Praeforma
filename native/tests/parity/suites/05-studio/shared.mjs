// 05-studio-*.mjs が共有する下ごしらえと代役 (suite ではない)。
// claude は偽の CLI (資料・補足に書いた「出力=<名前>」で出し方を変える)、Anatomia はプロセス内の代役 (プロジェクト名で答えを変える)。
import { fakeCli, fakeUpstream, replyJson } from '../../kit.mjs';

export const TOKEN = 'test-anatomia-token';

export function claude(_args, stdin) {
  const requirement = { title: 'HP を減らす', description: '敵に当たると減る', priority: 'must', category: 'data', preconditions: ['戦闘中'], postconditions: [1, null],
    acceptance: [{ text: '0 で終わる', level: 'event', kind: 'negative', expression: 'hp == 0' }, { text: '見た目', level: '不明' }] };
  const answer = JSON.stringify({ requirements: [{ ...requirement, targetKind: 'scene', targetName: 'ホーム' }, { title: null, targetKind: 'transition' }],
    domains: [{ name: '戦闘', description: '戦う' }], scenes: [{ name: 'ホーム' }] });
  const mode = /出力=(\w+)/.exec(stdin)?.[1];
  switch (mode) {
    case 'fenced': return `提案です。[1]\n\`\`\`json\n${answer}\n\`\`\`\n以上 {`;
    case 'prose': return `前置き ${answer} 後書き`;
    case 'text': return `  要件は${'ありません。'.repeat(120)}  `;
    case 'broken': return answer.replace('],"scenes"', ',],"scenes"');
    case 'empty': return '';
    case 'array': return '[]';
    case 'wrong': return '{"requirements":"x","domains":1}';
    case 'nullitem': return '{"requirements":[null]}';
    case 'fail': return { out: answer, err: `エラー${'詳'.repeat(2100)}`, code: 3 };
    default: return answer;
  }
}

const node = (id, name, filePath, kind = 'function') => ({ id, name, kind, sourceRange: { filePath, startLine: 1 } });
function graph(version) {
  return {
    nodes: [node('src/battle.ts', 'src/battle.ts', 'src/battle.ts', 'file'), node('src/battle.ts#hit', 'hit', 'src/battle.ts'),
      node('src/battle.ts#start', version === 1 ? 'startBattle' : 'startBattleNow', 'src/battle.ts'), node('src/home.ts#home', 'ホーム画面', 'src/ホーム.ts'),
      node('src/shop.ts#shop', 'shop', 'src/shop.ts'), ...(version === 1 ? [] : [node('src/battle.ts#end', 'endBattle', 'src/battle.ts')])],
    edges: [{ from: 'src/battle.ts#start', to: 'src/battle.ts#hit', kind: 'calls' }, { from: 'src/battle.ts#start', to: 'src/battle.ts#hit', kind: 'calls' },
      { from: 'src/battle.ts#start', to: 'src/battle.ts#hit', kind: 'overrides' }, { from: 'src/battle.ts', to: 'src/battle.ts#hit', kind: 'contains' },
      { from: 'src/battle.ts#hit', to: 'src/shop.ts#shop', kind: 'calls' }, { from: 'src/battle.ts', to: 'gone', kind: 'includes' }],
  };
}
const manyNodes = () => ({ nodes: Array.from({ length: 310 }, (_, i) => node(`n${i}`, `battle${String((i * 37) % 310).padStart(3, '0')}`, 'src/x.ts')),
  edges: Array.from({ length: 330 }, (_, i) => ({ from: `n${i % 310}`, to: `n${(i * 13) % 310}`, kind: 'includes' })) });
const VIEWS = { views: [{ domain: 'Battle', implementors: ['src/battle.ts#start', 'src/battle.ts#hit'] }, { domain: '戦闘', implementors: ['src/battle.ts', 'src/battle.ts#start', 'src/battle.ts#hit', 'gone'] }] };
const ORGANIZATION = { knowledgeHead: 'k-1', domains: [{ id: 'd', name: 'Battle', purpose: 'p', implementationStatus: 'implemented', extra: 1 }] };

async function fakeAnatomia() {
  const state = { version: 1 };
  const upstream = await fakeUpstream((req, res) => {
    const url = new URL(req.url, 'http://anatomia.test');
    const view = /^\/api\/projects\/([^/]+)\/(domain-view|domain-organization)$/.exec(url.pathname);
    const project = view ? decodeURIComponent(view[1]) : url.searchParams.get('project');
    const what = view ? view[2] : 'graph';
    if (project === 'missing') return replyJson(res, 404, { error: 'not_found' });
    if (project === 'broken') return replyJson(res, 500, { error: 'secret upstream text' });
    if (project === 'cut') return req.socket.destroy();
    if (project === 'shape' && what === 'graph') return replyJson(res, 200, { nodes: [{ id: 1 }], edges: [] });
    if (project === 'html') { res.writeHead(200, { 'content-type': 'text/html' }); return res.end('<html>'); }
    if (project === 'moved' && what === 'graph') { res.writeHead(302, { location: '/api/graph?project=org%2Fgame' }); return res.end(); }
    if (project === `no-${what}`) return replyJson(res, 503, {});
    if (project === `bad-${what}`) return replyJson(res, 200, { views: [{ domain: 1 }], domains: [{ id: 'd' }] });
    if (what === 'domain-view') return replyJson(res, 200, VIEWS);
    if (what === 'domain-organization') return replyJson(res, 200, project === 'headless' ? { domains: [] } : ORGANIZATION);
    return replyJson(res, 200, project === 'many' ? manyNodes() : graph(state.version));
  });
  return { ...upstream, state };
}

/** 1 つのプロジェクトに、対象になるドメイン・シーン・遷移・要件を作る。 */
export async function seedProject(kit, name = '冒険') {
  const { project } = await kit.seed('POST', '/api/projects', { name, org_id: 'org' });
  const P = `/api/projects/${project.id}`;
  const domain = (await kit.seed('POST', `${P}/domains`, { name: '戦闘', description: '敵と戦う' })).domain;
  const linked = (await kit.seed('POST', `${P}/domains`, { name: '別名', anatomia_domain: ' BATTLE ' })).domain;
  const home = (await kit.seed('POST', `${P}/layouts`, { name: 'ホーム', description: '最初の画面' })).layout;
  const shop = (await kit.seed('POST', `${P}/layouts`, { name: '店' })).layout;
  const object = (await kit.seed('POST', `${P}/objects`, { domain_id: domain.id, label: 'はじめる' })).object;
  await kit.seed('PUT', `${P}/layouts/${home.id}/objects`, { items: [{ object_id: object.id }] });
  const { rows: [placement] } = await kit.db.query('SELECT id FROM layout_objects WHERE layout_id = $1', [home.id]);
  const transitions = [];
  for (const body of [{ source_object_id: placement.id, trigger: 'tap', condition: 'HP > 0' }, { trigger: 'timeout' }, { trigger: 'event:x', label: '店へ battle' }])
    transitions.push((await kit.seed('POST', `${P}/transitions`, { from_layout_id: home.id, to_layout_id: shop.id, ...body })).transition);
  const target = { kind: 'domain', ref_id: domain.id };
  const spec = async (code, title, targets) => (await kit.seed('POST', `${P}/specs`, { code, title, targets, acceptance: [{ text: 'a' }] })).spec;
  await spec('S-1', '既存の要件 1', [target, { kind: 'layout', ref_id: home.id }]);
  await spec('S-2', '既存の要件 2', [target, { kind: 'transition', ref_id: transitions[0].id }]);
  const deleted = await spec('S-3', '消した要件', [target]);
  await kit.seed('DELETE', `${P}/specs/${deleted.id}`);
  return { id: project.id, P, S: `${P}/studio`, domain, linked, home, shop, transitions };
}

export const repo = (kit, project, name) => kit.db.query('UPDATE projects SET anatomia_repo = $2 WHERE id = $1', [project.id, name]);

export async function dumpGraph(kit) {
  await kit.dump('nodes', 'SELECT *, updated_at > created_at AS touched FROM code_graph_nodes ORDER BY project_id, target_kind, target_id, node_key COLLATE "C"');
  await kit.dump('edges', `SELECT e.*, f.node_key AS from_key, t.node_key AS to_key FROM code_graph_edges e JOIN code_graph_nodes f ON f.id = e.from_node JOIN code_graph_nodes t ON t.id = e.to_node
    ORDER BY e.project_id, e.target_kind, e.target_id, f.node_key COLLATE "C", t.node_key COLLATE "C", e.relation`);
  await kit.dump('runs', 'SELECT * FROM code_graph_runs ORDER BY created_at');
  await kit.dump('evidence', 'SELECT * FROM ux_evidence ORDER BY recorded_at');
  await kit.dump('audit', "SELECT * FROM audit_log WHERE action LIKE 'studio.%' OR action LIKE 'ux_evidence.%' ORDER BY id");
}

/** シナリオと境界の候補。候補は claude の解析が作るので、ここでは表へ直に入れる。 */
export async function seedProposal(kit, P, name) {
  const { scenario } = await kit.seed('POST', `${P}/ux-design/scenarios`, { name, actor: 'a', experience: 'e', visualDirection: 'v', goal: 'g', successOutcome: 's' });
  const analysis = `analysis-${scenario.id}`, id = `proposal-${scenario.id}`;
  await kit.db.query(`INSERT INTO ux_analysis_runs (id, scenario_id, scenario_revision, use_case_ids, use_case_revisions, visibility, status, requested_by)
    VALUES ($1, $2, 1, '[]', '{}', 'sensitive', 'completed', 'x')`, [analysis, scenario.id]);
  await kit.db.query(`INSERT INTO ux_boundary_proposals (id, analysis_id, scenario_id, use_case_ids, name, purpose, classification, confidence, rationale, revision)
    VALUES ($1, $2, $3, '[]', $4, 'p', 'core', 50, 'r', 3)`, [id, analysis, scenario.id, name]);
  return { scenario: scenario.id, id };
}

export const withAnatomia = async ({ work }) => {
  const anatomia = await fakeAnatomia();
  const cli = fakeCli(work, 'claude', claude);
  return { anatomia, cli, env: { PRAEFORMA_ANATOMIA_URL: `${anatomia.url}//`, PRAEFORMA_ANATOMIA_TOKEN: TOKEN, PRAEFORMA_CLAUDE_BIN: cli.bin },
    replace: new Map([[anatomia.url, '<anatomia>']]), cleanup: () => anatomia.close() };
};
