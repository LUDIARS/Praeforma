#!/usr/bin/env node
// Cc 連携・管理イベント・最近の出来事の期待値を Node 版のコードそのものから作る。
//   node --import tsx native/tools/gen-08-management-fixtures.mjs > native/tests/fixtures/08-management.json
// C++ の areas/a08_management が同じ入力で同じ結果を出すことを ctest (tests/areas/08_management_tests.cpp) で確かめる。
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const load = (path) => import(pathToFileURL(join(root, 'server', 'src', path)).href);
const { managementAuditAction } = await load('lib/management-audit-actions.ts');
const { buildManagementEvent } = await load('lib/management-event-payload.ts');
const { classifyManagementEventStatus, resolveManagementEventsUrl } = await load('lib/management-events-client.ts');
const { foldCcStatus } = await load('lib/cc-client.ts');
const { sliceSpecForTarget } = await load('lib/export/spec-slice.ts');
const { DASHBOARD_AUDIT_ACTIONS, mergeProjectEvents, parseEventLimit } = await load('lib/project-events.ts');

const attempt = (fn) => { try { return { value: fn() }; } catch { return { throws: true }; } };

// --- 送り先 --- (中身の無い末尾の "?" と "#" だけは入れない。Node 版の href には残り、C++ では落ちる。送る先は同じ)
const urls = [undefined, '', '  ', 'off', ' OFF ', 'http://127.0.0.1:11111', 'http://127.0.0.1:11111/foo', 'http://localhost:1', 'HTTP://LOCALHOST:80/a/../b c',
  'http://[::1]:9/x', 'http://[0:0:0:0:0:0:0:1]:9', 'http://127.1:5/e', 'http://0x7f.0.0.1/e', 'http://127.0.0.1.example.test/', 'http://127.0.0.256/', 'http://128.0.0.1/',
  'http://localhost.', 'http://sub.localhost/', 'https://cc.example.test', 'https://CC.example.test:443/events/', 'https://cc.example.test:8443/a%20b', 'https:cc.example.test/x',
  'https://cc.example.test/日本', 'https://cc.example.test/?a=1', 'https://cc.example.test/#a', 'https://u@cc.example.test/',
  'https://u:p@cc.example.test/', 'https://:p@cc.example.test/', 'http://cc.example.test/', 'ftp://127.0.0.1/', 'file:///etc/hosts', '127.0.0.1:11111', 'cc', 'https://', 'http://127.0.0.1:99999/'];
const targets = [];
for (const url of urls) {
  targets.push({ env: url === undefined ? {} : { CONCORDIA_URL: url } });
  targets.push({ env: url === undefined ? { CONCORDIA_MANAGEMENT_EVENTS_URL: '' } : { CONCORDIA_MANAGEMENT_EVENTS_URL: url } });
}
targets.push({ env: { CONCORDIA_MANAGEMENT_EVENTS_URL: 'off', CONCORDIA_URL: 'http://127.0.0.1:1' } }, { env: { CONCORDIA_MANAGEMENT_EVENTS_URL: ' ', CONCORDIA_URL: 'http://127.0.0.1:1/z' } },
  { env: { CONCORDIA_MANAGEMENT_EVENTS_URL: 'https://cc.example.test/e', CONCORDIA_URL: 'off' } }, { env: { CONCORDIA_MANAGEMENT_EVENTS_URL: 'bad', CONCORDIA_URL: 'http://127.0.0.1:1' } });
for (const target of targets) Object.assign(target, attempt(() => resolveManagementEventsUrl(target.env)));

// --- イベントの内容。origin は発火点が渡すもの (断片と監査は無し、再構成と会話の提案は ai) ---
const change = { entity: 'spec', operation: 'updated', projectId: 'KD', targetId: 'spec-1', changeId: 'audit:42', observedAt: '2026-11-21T17:00:00.123Z' };
const changes = [change,
  ...['spec', 'scene', 'domain'].flatMap((entity) => ['created', 'updated', 'deleted'].map((operation) => ({ ...change, entity, operation }))),
  { ...change, changeId: 'fragment:created', operation: 'created' },
  { ...change, changeId: 'reconstruction:confirmed', origin: 'ai' }, { ...change, changeId: 'proposal:01ABC:0', origin: 'ai' },
  { ...change, origin: 'system' }, { ...change, projectId: '非公開', targetId: '設計"\\\n' }, { ...change, projectId: 'p'.repeat(64), targetId: 't'.repeat(128) },
  { ...change, projectId: 'p'.repeat(65), targetId: 't'.repeat(129) }, { ...change, projectId: '-a', targetId: '.a' }, { ...change, projectId: 'a/b', targetId: 'a:b' },
  { ...change, projectId: '', targetId: '' }, { ...change, projectId: 'a._-9', targetId: 'Z._-0' }, { ...change, observedAt: '1970-01-01T00:00:00.000Z' },
  { ...change, observedAt: '1969-12-31T23:59:59.999Z' }, { ...change, observedAt: 'x' }]
  .map((input) => { const { value, throws } = attempt(() => buildManagementEvent(input)); return throws ? { input, throws } : { input, json: JSON.stringify(value) }; });

// --- 操作の対応 ---
const actionNames = ['spec.create', 'spec.update', 'spec.delete', 'spec.targets_replace', 'spec.acceptance_replace', 'layout.create', 'layout.update', 'layout.delete',
  'layout.placements_replace', 'scene.save', 'domain.create', 'domain.update', 'domain.delete', 'domain.definition.update', 'domain.business.assign', 'domain.requirement.link',
  ...Object.keys(DASHBOARD_AUDIT_ACTIONS), 'widget.create', 'camera.create', 'cc.send', 'conversation.apply', 'project.update', 'spec', '', 'SPEC.CREATE'];
const actions = [...new Set(actionNames)].map((action) => ({ action, event: managementAuditAction(action) ?? null }));

// --- 対象の節 ---
const requirement = (code, extra = {}) => ({ code, title: `要件${code}`, description: null, priority: 'must', category: 'behavior', acceptance: [], ...extra });
const widget = (placementId, extra = {}) => ({ placementId, objectId: `o-${placementId}`, name: `名前${placementId}`, widget: null, label: null, action: null, domainName: null, ...extra });
const transition = (id, extra = {}) => ({ id, fromLayoutId: 'L1', toLayoutId: 'L2', sourcePlacementId: null, trigger: 'tap', condition: '', label: null, ordinal: 0, ...extra });
const model = {
  projectName: 'P', anatomiaRepo: null,
  screens: [
    { id: 'L1', name: 'タイトル', description: '説明\n2行目', kind: 'ui-2d', domainName: 'D', anatomiaDomain: 'title-screen',
      widgets: [widget('W1', { widget: 'button', label: 'はじめる', action: 'start' }), widget('W2', { label: '' }), widget('W3')],
      requirements: [requirement('S-1', { description: '本文', acceptance: ['条件1', '条件2'] }), requirement('S-2')] },
    { id: 'L2', name: 'ホーム', description: '', kind: 'ui-2d', domainName: null, anatomiaDomain: null, widgets: [], requirements: [requirement('S-3')] },
  ],
  transitions: [transition('T1', { sourcePlacementId: 'W1' }), transition('T2', { sourcePlacementId: 'W2', condition: 'x > 1' }), transition('T3', { sourcePlacementId: 'gone', label: '  ' }),
    transition('T4', { label: ' 直接 ', toLayoutId: 'missing', condition: 'c' }), transition('T5', { fromLayoutId: 'missing', sourcePlacementId: 'W3' }), transition('T6', { fromLayoutId: 'L2', toLayoutId: 'L1' })],
  domains: [{ id: 'D1', name: '共通', description: null, anatomiaDomain: 'common', requirements: [requirement('S-1', { title: 'ドメイン側' }), requirement('S-9', { description: 'd', acceptance: ['a'] })] },
    { id: 'D2', name: '空', description: null, anatomiaDomain: '', requirements: [requirement('S-10')] }],
  ccLinks: [],
};
const slices = [['layout', 'L1'], ['layout', 'L2'], ['layout', 'no'], ...['T1', 'T2', 'T3', 'T4', 'T5', 'T6', 'no'].map((id) => ['transition', id]),
  ...['S-1', 'S-2', 'S-3', 'S-9', 'S-10', 's-1', ''].map((id) => ['spec', id])].map(([kind, id]) => ({ kind, id, slice: sliceSpecForTarget(model, kind, id) }));

// --- 最近の出来事。時刻は ms (DB の値からの変換は突き合わせで見る) ---
const T = Date.parse('2026-11-19T03:00:00.000Z');
const fragment = (id, extra = {}) => ({ id, content: 'x', source: 'pf', created_by: 'u1', created_at: T, ...extra });
const audit = (id, action, extra = {}) => ({ id, action, target_kind: 'spec', target_id: 'S', actor_display_name: '山田', actor_user_id: 'u1', created_at: T, ...extra });
const contents = ['  ボタンを\n大きく  ', '\u3000a\u00a0\ufeff\tb\u2028c ', 'あ'.repeat(80), 'あ'.repeat(81), `${'a'.repeat(79)}😀b`, `${'a'.repeat(78)}😀bc`, `${'😀'.repeat(41)}`,
  `${'a'.repeat(79)} b`, '"\\/\u0001\u007f<>&', ' ', '', null];
const merges = [
  { fragments: contents.map((content, i) => fragment(`F${i}`, { content, created_at: T - i })), versions: [], audits: [], limit: 100 },
  // 同じ時刻は id の大きい順。種類が混ざっても同じ
  { fragments: [fragment('A'), fragment('B')], versions: [{ id: 'V', version: '1.0.0', kind: 'release', created_at: T }], audits: [audit('9', 'spec.create'), audit('10', 'spec.update'), audit('8', 'scene.save')], limit: 4 },
  { fragments: [fragment('A', { source: '', created_by: 'me' }), fragment('B', { source: ' ', created_by: ' ' }), fragment(' '), fragment('C', { created_at: null }), fragment('D', { source: ' s ' })],
    versions: [{ id: 'V1', version: '', kind: 'reconstruction', created_at: T + 1 }, { id: 'V2', version: '1.2.0', kind: 'reconstruction', created_at: T + 2 }, { id: 'V3', version: ' ', kind: null, created_at: T + 3 }, { id: '', version: '1', kind: 'x', created_at: T }], audits: [], limit: 30 },
  { fragments: [], versions: [], limit: 100, audits: [...Object.keys(DASHBOARD_AUDIT_ACTIONS).map((action, i) => audit(String(i), action, { created_at: T + i })),
    audit('90', 'project.update'), audit('91', 'spec.create', { target_kind: 'unknown' }), audit('92', 'spec.create', { target_id: null }), audit('93', 'spec.create', { target_kind: 'layout', actor_display_name: null }),
    audit('94', 'spec.create', { target_kind: 'object', actor_display_name: ' ', actor_user_id: '' }), audit('95', 'spec.create', { target_kind: 'fragment' }), audit('96', 'spec.create', { created_at: null }), audit('97', null)] },
  { fragments: [], versions: [], audits: [], limit: 1 },
].map((input) => ({ input, body: JSON.stringify({ items: mergeProjectEvents(input), limit: input.limit }) }));

const limits = [undefined, '', '0', '1', '30', '100', '101', '1e400', '1e1', '0x10', ' 5 ', '1.0', '1.5', '-1', 'x', 'NaN', '99999999999999999999'].map((text) => ({ text: text ?? null, ...attempt(() => parseEventLimit(text)) }));

process.stdout.write(`${JSON.stringify({
  targets, changes, actions, limits, slices: { model, cases: slices }, merges,
  statuses: [100, 199, 200, 204, 299, 301, 302, 304, 399, 400, 409, 429, 499, 500, 503, 599].map((status) => ({ status, delivery: classifyManagementEventStatus(status) })),
  runs: ['completed', 'failed', 'spawn_failed', 'launching', 'spawned', 'running', 'blocked', 'queued', 'done', '', null].map((raw) => ({ raw, status: foldCcStatus(raw) })),
}, null, 1)}\n`);
