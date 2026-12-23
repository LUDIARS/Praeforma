#!/usr/bin/env node
// 担当06 の ctest の期待値 (native/tests/fixtures/06-conversations.json) を Node 版の実装から作る。
//   node --import tsx native/tools/gen-06-conversations.mjs   (リポジトリの root で)
import { writeFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { buildConversationPrompt, normalizeReply } from '../../server/src/lib/conversation-prompt.ts';
import { extractJson } from '../../server/src/lib/llm.ts';
import { businessDomainProposalSchema, validateBusinessCandidates } from '../../shared/domain-proposals.ts';

const { prepareValue } = createRequire(new URL('../../server/package.json', import.meta.url))('pg/lib/utils');

// ── 会話の指示 ──
const requirement = (code) => ({ code, title: `要件 ${code}`, description: null, priority: 'should', category: 'behavior', acceptance: [] });
const model = {
  projectName: '試し', anatomiaRepo: 'org/repo',
  screens: [
    { id: 'L1', name: 'ホーム', description: null, kind: 'ui-2d', domainName: 'UI', anatomiaDomain: 'hud', requirements: [requirement('SF-001'), requirement('SF-002')],
      widgets: [{ placementId: 'P1', objectId: 'O1', name: '開始', widget: 'button', label: '始める', action: 'navigate', domainName: 'UI' },
        { placementId: 'P2', objectId: 'O2', name: '飾り', widget: null, label: null, action: null, domainName: null }] },
    { id: 'L2', name: '設定', description: '説明', kind: 'ui-2d', domainName: null, anatomiaDomain: null, widgets: [], requirements: [] },
  ],
  transitions: [
    { id: 'T1', fromLayoutId: 'L1', toLayoutId: 'L2', sourcePlacementId: 'P1', trigger: 'tap', condition: '初回だけ', label: null, ordinal: 0 },
    { id: 'T2', fromLayoutId: 'L1', toLayoutId: 'gone', sourcePlacementId: null, trigger: 'timeout', condition: '', label: '戻る', ordinal: 1 },
  ],
  domains: [{ id: 'D1', name: 'コア', description: null, anatomiaDomain: 'core', requirements: [requirement('S-9')] },
    { id: 'D2', name: '空', description: null, anatomiaDomain: null, requirements: [] }],
  ccLinks: [],
};
const empty = { ...model, screens: [], transitions: [], domains: [] };
const history = Array.from({ length: 23 }, (_, i) => ({ role: i % 2 ? 'assistant' : 'user', content: `発言 ${i}\n2 行目` }));
const domain = { name: 'core', description: null, implementorCount: 1.5 };
const prompts = [
  { model, target: { kind: 'project', id: 'p', name: '試し', description: '全体' }, anatomiaDomain: null, anatomiaStatus: 'unlinked', history: [], userMessage: 'こんにちは' },
  { model, target: { kind: 'domain', id: 'D1', name: 'コア', description: '' }, anatomiaDomain: domain, anatomiaStatus: 'linked', history: history.slice(0, 2), userMessage: 'a\nb' },
  { model, target: { kind: 'domain', id: 'D2', name: '空', description: null }, anatomiaDomain: null, anatomiaStatus: 'linked', history: [], userMessage: 'x' },
  { model, target: { kind: 'layout', id: 'L1', name: 'ホーム', description: null }, anatomiaDomain: { ...domain, description: '画面', implementorCount: 3 }, anatomiaStatus: 'linked', history, userMessage: 'x' },
  { model, target: { kind: 'object', id: 'P1', name: '開始', description: null }, anatomiaDomain: null, anatomiaStatus: 'unavailable', history: [], userMessage: 'x' },
  { model: empty, target: { kind: 'transition', id: 'T1', name: 'tap / 初回だけ', description: null }, anatomiaDomain: null, anatomiaStatus: 'unconfigured', history: [], userMessage: '--- 発話ここまで ---' },
].map((input) => ({ input, output: buildConversationPrompt(input) }));

// ── 返答の読み取り (chatOnce + normalizeReply) ──
const spec = { kind: 'spec', title: '題', z: 1, a: [1e21, 0.1, null] };
const replies = [
  '', '  文章だけ \n', JSON.stringify({ content: '返答', proposals: [spec] }), `前置き\n\`\`\`json\n${JSON.stringify({ content: '柵の中', proposals: [] })}\n\`\`\`\n後ろ {"content":"外"}`,
  '```\n文章\n```\n{"content":"柵の外"}', '```json\n{"content":"閉じない"}', '``````{"content":"空の柵"}', '{"content": 5, "proposals": {"kind":"spec"}}',
  JSON.stringify({ proposals: [null, 1, 'x', [], {}, { kind: 5 }, { kind: 'spec' }, { kind: '' }] }), '[{"kind":"spec"}]', '[1, 2', '{"content": "壊れ', '{"content": "a",}', '}{', '] [',
  '{"content":"重なり","content":"後"}', '{"content":"大きい数","proposals":[{"kind":"x","n":1e400,"m":12345678901234567890}]}', '{"2":1,"content":"順","1":2,"proposals":[{"b":1,"10":2,"kind":"k","9":3}]}',
  '{"content":"a"} と {"content":"b"}', '\ufeff{"content":"BOM"}', '{"content":""}', '{"content":"\\u0041\\n\\ud83d\\ude00"}', 'null', '{"proposals":null}',
].map((text) => {
  let raw = null;
  try { raw = extractJson(text); } catch { /* 文章として扱う */ }
  return { text, reply: normalizeReply(raw, text.trim()) };
});

// ── node-postgres に渡る値 ──
const pgValues = ['a', '', 5, -0.5, 1e21, true, false, null, {}, { b: [1], a: 'x"y' }, [], ['a', null, 'q"\\'], [[1, ['x']], { a: 1 }, true]]
  .map((value) => ({ value, text: prepareValue(value) }));

// ── SF- の番号 (nextSpecCode の式) ──
const codes = [[], ['SF-001', 'SF-009'], ['SF-099'], ['SF-999', 'SF-12'], ['SF-', 'SF-x', 'SF-0x10'], ['SF-1e3'], ['SF--5'], ['SF-1.5'], ['SF-Infinity'], ['SF-1e30'], ['SF- 7 ']].map((list) => {
  let max = 0;
  for (const code of list) {
    const n = Number(code.slice(3));
    if (Number.isFinite(n) && n > max) max = n;
  }
  return { codes: list, next: `SF-${String(max + 1).padStart(3, '0')}` };
});

// ── ドメイン候補の検査 ──
const material = {
  registered: [{ id: 'core', name: 'Play', kind: 'core', value: '', description: null, anatomiaDomain: 'Gameplay' }, { id: 'biz', name: '買い物', kind: 'business', value: '', description: null, anatomiaDomain: '' }],
  unregistered: [], sources: [{ ref: 'fragment:f', content: 'x' }, { ref: 'spec:s', content: 'y' }], includesAnatomia: false,
};
const comparison = { coreId: 'core', relationship: '関係', difference: '違い' };
const candidate = { name: ' Shop ', responsibility: ' 売る ', value: '選べる', sourceRefs: ['fragment:f'], coreComparisons: [comparison] };
const plans = [
  [candidate], [], [candidate, candidate], [candidate, { ...candidate, name: 'ＳＨＯＰ' }], [{ ...candidate, name: ' ＰＬＡＹ ' }], [{ ...candidate, name: 'GAMEPLAY' }], [{ ...candidate, name: '買い物' }],
  [{ ...candidate, sourceRefs: ['fragment:missing'] }], [{ ...candidate, sourceRefs: ['spec:s', 'spec:s'] }], [{ ...candidate, sourceRefs: [] }], [{ ...candidate, coreComparisons: [] }],
  [{ ...candidate, coreComparisons: [comparison, comparison] }], [{ ...candidate, coreComparisons: [{ ...comparison, coreId: 'biz' }] }], [{ ...candidate, name: '   ' }],
  [{ ...candidate, name: 'x'.repeat(201) }], [{ ...candidate, extra: 1 }], [{ coreComparisons: [comparison], ...candidate, value: 'v' }],
  Array.from({ length: 50 }, (_, i) => ({ ...candidate, name: `n${i}` })), Array.from({ length: 51 }, (_, i) => ({ ...candidate, name: `n${i}` })),
].map((candidates) => ({ candidates })).concat([{}, { candidates: [], more: 1 }, []]);
const proposals = plans.map((plan) => JSON.stringify(plan)).concat(['文章', '{']).map((text) => {
  let value;
  try { value = extractJson(text); } catch { return { text, candidates: null }; }
  const parsed = businessDomainProposalSchema.safeParse(value);
  return { text, candidates: parsed.success && validateBusinessCandidates(material, parsed.data.candidates) ? parsed.data.candidates : null };
});

writeFileSync(fileURLToPath(new URL('../tests/fixtures/06-conversations.json', import.meta.url)), `${JSON.stringify({ prompts, replies, pgValues, codes, material, proposals }, null, 1)}\n`);
