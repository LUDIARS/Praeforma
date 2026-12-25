// 範囲のつなぎ目: 管理イベント (08) が、会話の提案の適用 (06)・Notion の取り込み (04)・定義の保存 (07) からも 1 回ずつ届くことと、
// 外部の応答を待つ要求が並んでいても、ほかの要求に答えること。相手はすべてこのプロセスの中の代役。
import assert from 'node:assert/strict';
import { readFileSync, realpathSync, rmSync, writeFileSync } from 'node:fs';
import { fakeCli, fakeUpstream, replyJson } from '../kit.mjs';
import { repoRoot, send } from '../lib.mjs';
import { fakeNotion } from './04-notion-sync.mjs';
import { describeEvents } from './08-management.mjs';

const BOARD = '12345678-1234-4000-8000-000000000001';
const CARD = '00000000-0000-4000-8000-000000000001';

async function events(kit) {
  const { cc, notion } = kit.setup;
  const { project } = await kit.seed('POST', '/api/projects', { name: 'つなぎ目', org_id: 'org' });
  const P = `/api/projects/${project.id}`;
  await kit.db.query("UPDATE projects SET anatomia_repo = 'game' WHERE id = $1", [project.id]);
  let sent = 0;
  const write = async (label, method, path, status, body, count) => {
    const res = await kit.request(label, { method, path: P + path, status, body });
    sent += count;
    await kit.until(`${sent} events`, () => cc.requests.length >= sent);
    return JSON.parse(res.body);
  };

  const { domain } = await write('create a domain', 'POST', '/domains', 201, { name: 'Core' }, 1);
  // 07: 定義の保存 (監査の行から)
  await write('save the definition', 'PUT', `/domain-definitions/${domain.id}`, 200,
    { kind: 'core', value: '核', sceneIds: [], anatomiaDomain: null, expectedRevision: 0 }, 1);
  await write('link the definition', 'PUT', `/domain-definitions/${domain.id}`, 200,
    { kind: 'core', value: '核', sceneIds: [], anatomiaDomain: 'player', expectedRevision: 1 }, 1);

  // 06: 会話の提案の適用。要件だけが届き、origin は ai
  const turn = await write('talk', 'POST', '/conversations', 201, { target_kind: 'project', target_id: project.id, message: '要件を足して' }, 0);
  const applied = await write('apply', 'POST', `/conversations/${turn.conversation.id}/messages/${turn.assistantId}/apply`, 200, { indices: [0, 1] }, 2);
  await write('apply again', 'POST', `/conversations/${turn.conversation.id}/messages/${turn.assistantId}/apply`, 200, { indices: [0, 1] }, 0);

  // 04: Notion からの取り込み。2 回目は届かない
  notion.add(CARD, BOARD, { '概要': { title: [{ type: 'text', text: { content: '仕様案' } }] } });
  await write('notion settings', 'PUT', '/notion-sync', 200, { dataSourceId: BOARD, team: '開発', autoSync: false }, 0);
  const first = await write('notion run', 'POST', '/notion-sync/run', 200, undefined, 1);
  assert.equal(first.imported, 1);
  await write('notion run again', 'POST', '/notion-sync/run', 200, undefined, 0);

  await new Promise((ok) => setTimeout(ok, 500)); // 二重に届かないこと
  kit.record('event count', { expected: sent, received: cc.requests.length });
  const proposals = applied.applied.map(({ index, id }) => ({ label: `proposal ${index}`, project_id: project.id, target_id: id, change: `proposal:${turn.assistantId}:${index}` }));
  const received = await describeEvents(kit, cc.requests, proposals);
  // 取り込みは、断片の行の時刻ではなく送る側の時計を入れる
  for (const event of received) kit.record('event', { ...event, body: event.body.replace('<wrong time>', '<at>') });
  assert.equal(received.filter((e) => JSON.parse(e.body.replace(/<at>|<wrong time>/, '0')).origin === 'ai').length, 2);
  for (const event of received) assert.match(event.body, /"event_key":"</, 'an event does not match a saved row');
}

async function busy(kit) {
  const { slow } = kit.setup;
  const { project } = await kit.seed('POST', '/api/projects', { name: '混雑', org_id: 'org' });
  await kit.db.query("UPDATE projects SET anatomia_repo = 'slow' WHERE id = $1", [project.id]);
  const waiting = Array.from({ length: 16 }, () => send(kit.targetPort, 'GET', `/api/projects/${project.id}/anatomia/domains`, kit.defaultHeaders));
  await kit.until('16 requests wait for the upstream', () => slow.length === 16, 10_000);
  const started = Date.now();
  const health = await send(kit.targetPort, 'GET', '/api/health', {});
  const list = await send(kit.targetPort, 'GET', `/api/projects/${project.id}/domains`, kit.defaultHeaders);
  kit.record('answered while waiting', [health.status, list.status, Date.now() - started < 2000, slow.length]);
  await kit.request('the 17th wait is refused', { method: 'GET', path: `/api/projects/${project.id}/anatomia/domains`, status: 429 });
  for (const answer of slow.splice(0)) answer();
  kit.record('waiting requests', (await Promise.all(waiting)).map((res) => res.status));
}

const PNG = Buffer.from('iVBORw0KGgoA/w==', 'base64').toString('latin1');
const imageForm = (fields = {}) => Buffer.from([
  ...Object.entries(fields).map(([name, value]) => `--pf-busy\r\ncontent-disposition: form-data; name="${name}"\r\n\r\n${value}\r\n`),
  `--pf-busy\r\ncontent-disposition: form-data; name="image"; filename="a.png"\r\ncontent-type: image/png\r\n\r\n${PNG}\r\n--pf-busy--\r\n`,
].join(''), 'latin1');
const FORM = { 'content-type': 'multipart/form-data; boundary=pf-busy' };

/** LLM を使う口を全部呼べる project。calls は [名前, 経路, 本文, 見出し] */
async function llmProject(kit, name) {
  const { project } = await kit.seed('POST', '/api/projects', { name, org_id: 'org' });
  const P = `/api/projects/${project.id}`;
  await kit.db.query("UPDATE projects SET anatomia_repo = 'game' WHERE id = $1", [project.id]);
  const { domain } = await kit.seed('POST', `${P}/domains`, { name: 'Core' });
  const { layout } = await kit.seed('POST', `${P}/layouts`, { name: 'Scene' });
  const { spec } = await kit.seed('POST', `${P}/specs`, { code: 'S-1', title: 'Message',
    targets: [{ kind: 'domain', ref_id: domain.id }, { kind: 'layout', ref_id: layout.id }] });
  await kit.seed('POST', `${P}/spec-fragments`, { content: '断片', sourceEventId: '00000000-0000-4000-8000-000000000002' });
  const { scenario } = await kit.seed('POST', `${P}/ux-design/scenarios`, { name: 's', actor: 'a', experience: 'e', goal: 'g', successOutcome: 's' });
  const UX = `${P}/ux-design/scenarios/${scenario.id}`;
  await kit.seed('POST', `${UX}/use-cases`, { title: 'u', userIntent: 'u', trigger: 't', successOutcome: 's' });
  return { project, scenario, P, calls: {
    parts: [`${P}/layouts/${layout.id}/scene-editor/suggest-parts`, {}],
    manual: [`${P}/manuals/generate`, { id: '00000000-0000-4000-8000-000000000001', expectedRevision: 0, specId: spec.id,
      implementation: { reference: 'sample', version: '1', content: 'Sample message is on the screen.' } }],
    reconstruction: [`${P}/spec-versions/reconstructions`, null],
    image: [`${UX}/canvas/image-analysis`, imageForm({ expected_canvas_revision: '1' }), FORM],
    scene: [`${P}/layouts/${layout.id}/scene-editor/analyze`, imageForm(), FORM],
    ingest: [`${P}/studio/ingest`, { material: 'x' }],
    requirements: [`${P}/studio/suggest`, { target_kind: 'domain', target_id: domain.id }],
    conversation: [`${P}/conversations`, { target_kind: 'project', target_id: project.id, message: 'm' }],
    boundary: [`${UX}/analysis`, { expected_revision: 1 }],
  } };
}

/** LLM の枠 4 つを、答えない CLI で埋める。DB の接続を持ったまま待つ作りだと、接続が枠の数だけ増える。 */
async function llmBusy(kit) {
  const { cli, release } = kit.setup;
  const { project, scenario, P, calls } = await llmProject(kit, 'LLM の混雑');
  const post = (path, body, headers = {}) => send(kit.targetPort, 'POST', path, { ...kit.defaultHeaders, ...headers },
    Buffer.isBuffer(body) ? body : JSON.stringify(body));
  const get = (path) => send(kit.targetPort, 'GET', path, kit.defaultHeaders);
  const connections = async () => Number((await kit.db.query('SELECT count(*) AS n FROM pg_stat_activity WHERE datname = current_database()')).rows[0].n);

  await get(`${P}/domains`);
  const before = await connections();
  const waiting = [];
  for (const [path, body, headers] of [calls.parts, calls.manual, calls.reconstruction, calls.image]) {
    // 待たずに答えたら、その答えで落とす
    const answer = post(path, body, headers);
    waiting.push(answer);
    await Promise.race([
      kit.until(`${waiting.length} CLI calls`, () => cli.calls().length === waiting.length),
      answer.then((res) => assert.fail(`${path} answered ${res.status} ${res.body}`)),
    ]);
  }

  const started = Date.now();
  const health = await send(kit.targetPort, 'GET', '/api/health', {});
  const healthMs = Date.now() - started;
  const list = await get(`${P}/domains`);
  const after = await connections();
  kit.record('answered while waiting for the LLM', [health.status, list.status, healthMs < 1000]);
  assert.ok(after - before <= 1, `DB connections grew from ${before} to ${after}`);

  // 5 つめからは、どの口も待たせずに断り、行を残さない
  for (const name of ['ingest', 'requirements', 'conversation', 'boundary']) {
    const [path, body] = calls[name];
    await kit.request(`${name} is refused`, { method: 'POST', path, status: 429, body });
  }
  await kit.dump('refused work leaves no rows', `SELECT (SELECT count(*) FROM spec_conversations WHERE project_id='${project.id}') AS conversations,
    (SELECT count(*) FROM ux_analysis_runs WHERE scenario_id='${scenario.id}') AS analyses`);

  writeFileSync(release, '');
  kit.record('LLM requests', (await Promise.all(waiting)).map((res) => res.status));
  kit.record('CLI calls', cli.calls().length);
  await kit.request('a free slot is used again', { method: 'POST', path: calls.ingest[0], status: 502, body: calls.ingest[1] });
}

/** どの口も同じ形で CLI を起動し、失敗の応答に標準エラーと実行ファイルの場所を入れない。 */
async function llmLaunch(kit) {
  const { cli, where } = kit.setup;
  const { calls } = await llmProject(kit, 'LLM の起動');
  const ask = (label, [path, body, headers]) => kit.request(label, { method: 'POST', path, status: 502, headers,
    ...(Buffer.isBuffer(body) ? { raw: body } : { body }), check: (res) => assert.ok(!res.body.includes('CLI の内情')) });
  for (const [name, call] of Object.entries(calls)) {
    await ask(`${name} fails`, call);
    const { args } = cli.calls().at(-1);
    kit.record(`${name} args`, args);
    assert.deepEqual(args.slice(0, 10), ['-p', '--tools', '', '--disable-slash-commands', '--no-session-persistence', '--setting-sources', '',
      '--strict-mcp-config', '--mcp-config', '{"mcpServers":{}}'], name);
    assert.equal(where(), realpathSync(repoRoot), name);
  }
  assert.equal(cli.calls().length, Object.keys(calls).length);
  await ask('too much output', [calls.ingest[0], { material: '長すぎる出力' }]);
  if (process.platform === 'win32') return; // 起動できない理由の種類が、シェル経由では変わる
  rmSync(cli.file);
  const [path, body] = calls.ingest;
  await kit.request('no CLI', { method: 'POST', path, status: 503, body, check: (res) => assert.ok(!res.body.includes(cli.bin)) });
}

export default [
  {
    name: '11-events',
    async setup({ work }) {
      const cc = await fakeUpstream((req, res) => { res.writeHead(200); res.end(); });
      const anatomia = await fakeUpstream((req, res) => replyJson(res, 200, { views: [{ domain: 'player', implementorCount: 1 }] }));
      const notion = await fakeNotion();
      const cli = fakeCli(work, 'claude', async () => ({ out: JSON.stringify({ content: '足します', proposals: [
        { kind: 'spec', title: '敵が出る', description: '説明', acceptance: ['出ること'] }, { kind: 'spec', title: '敵が消える' }] }) }));
      return {
        cc, notion, originMap: { 'https://api.notion.com': notion.url },
        env: { CONCORDIA_MANAGEMENT_EVENTS_URL: `${cc.url}/events`, PRAEFORMA_ANATOMIA_URL: anatomia.url, PRAEFORMA_NOTION_TOKEN: 'mock-notion-token', PRAEFORMA_CLAUDE_BIN: cli.bin },
        helperEnv: { CONCORDIA_MANAGEMENT_EVENTS_URL: 'off', PRAEFORMA_NOTION_TOKEN: undefined },
        cleanup: () => { cc.close(); anatomia.close(); notion.close(); },
      };
    },
    run: events,
  },
  {
    name: '11-busy',
    async setup() {
      const slow = [];
      const anatomia = await fakeUpstream((req, res) => { slow.push(() => replyJson(res, 200, { views: [] })); });
      return { slow, env: { PRAEFORMA_ANATOMIA_URL: anatomia.url }, cleanup: anatomia.close };
    },
    run: busy,
  },
  {
    name: '11-llm-busy',
    async setup({ work }) {
      const anatomia = await fakeUpstream((req, res) => replyJson(res, 200, { views: [] }));
      const cli = fakeCli(work, 'claude', async () => {
        const fs = require('node:fs');
        for (let i = 0; i < 3000 && !fs.existsSync(process.argv[1] + '.go'); i += 1) await new Promise((ok) => setTimeout(ok, 20));
        return { err: 'stop', code: 7 };
      });
      return { cli, release: `${cli.bin}.go`, env: { PRAEFORMA_CLAUDE_BIN: cli.bin, PRAEFORMA_ANATOMIA_URL: anatomia.url }, cleanup: anatomia.close };
    },
    run: llmBusy,
  },
  {
    name: '11-llm-launch',
    async setup({ work }) {
      const anatomia = await fakeUpstream((req, res) => replyJson(res, 200, { domains: [] }));
      const cli = fakeCli(work, 'claude', async (args, text) => {
        require('node:fs').writeFileSync(process.argv[1] + '.cwd', process.cwd());
        return text.includes('長すぎる出力') ? { out: 'x'.repeat(1024 * 1024 + 1) } : { err: 'CLI の内情', code: 7 };
      });
      return { cli, where: () => readFileSync(`${cli.bin}.cwd`, 'utf8'), env: { PRAEFORMA_CLAUDE_BIN: cli.bin, PRAEFORMA_ANATOMIA_URL: anatomia.url },
        cleanup: anatomia.close };
    },
    run: llmLaunch,
  },
];
