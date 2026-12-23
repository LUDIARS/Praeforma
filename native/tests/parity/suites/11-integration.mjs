// 範囲のつなぎ目: 管理イベント (08) が、会話の提案の適用 (06)・Notion の取り込み (04)・定義の保存 (07) からも 1 回ずつ届くことと、
// 外部の応答を待つ要求が並んでいても、ほかの要求に答えること。相手はすべてこのプロセスの中の代役。
import assert from 'node:assert/strict';
import { fakeCli, fakeUpstream, replyJson } from '../kit.mjs';
import { send } from '../lib.mjs';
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
  for (const answer of slow.splice(0)) answer();
  kit.record('waiting requests', (await Promise.all(waiting)).map((res) => res.status));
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
];
