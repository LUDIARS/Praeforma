// 要件定義モード (Studio): claude に頼む提案と資料の取り込み。
// 形の違う出力の細かい組み合わせは ctest (05_studio_tests.cpp、期待値は Node から作る) で見る。
import { fakeCli } from '../kit.mjs';
import { claude, dumpGraph, seedProject } from './05-studio/shared.mjs';

async function suggestions(kit) {
  const p = await seedProject(kit), other = await seedProject(kit, '別');
  const post = (label, path, status, body, extra = {}) => kit.request(label, { method: 'POST', path: `${p.S}${path}`, status, body, ...extra });

  await post('ingest', '/ingest', 200, { material: '画面一覧\n- ホーム', kind: 'screen-list' });
  await post('ingest default kind', '/ingest', 200, { material: `${'長い資料。'.repeat(5000)}`, extra: 1 });
  for (const [mode, status] of [['fenced', 200], ['prose', 200], ['array', 200], ['text', 502], ['broken', 502], ['empty', 502], ['wrong', 500], ['nullitem', 500], ['fail', 502]]) {
    await post(`ingest ${mode}`, '/ingest', status, { material: `出力=${mode}` });
    await post(`suggest ${mode}`, '/suggest', status, { target_kind: 'domain', target_id: p.domain.id, note: `出力=${mode}` });
  }
  for (const [label, body] of Object.entries({ none: undefined, empty: {}, blank: { material: '' }, long: { material: 'x'.repeat(50_001) }, kind: { material: 'x', kind: 'pdf' }, array: [] }))
    await post(`ingest invalid ${label}`, '/ingest', 400, body);
  await post('ingest not json', '/ingest', 400, undefined, { raw: '{"material":' });

  await post('suggest domain', '/suggest', 200, { target_kind: 'domain', target_id: p.domain.id });
  await post('suggest scene', '/suggest', 200, { target_kind: 'scene', target_id: p.home.id, note: '急いで作る' });
  await post('suggest scene without requirements', '/suggest', 200, { target_kind: 'scene', target_id: p.shop.id, note: '' });
  for (const [i, transition] of p.transitions.entries()) await post(`suggest transition ${i}`, '/suggest', 200, { target_kind: 'transition', target_id: transition.id });
  await kit.db.query('UPDATE layouts SET description = $2 WHERE id = $1', [p.shop.id, '']);
  await post('suggest scene with an empty description', '/suggest', 200, { target_kind: 'scene', target_id: p.shop.id });
  for (const [kind, id] of [['domain', p.home.id], ['scene', p.domain.id], ['transition', p.domain.id], ['domain', other.domain.id], ['scene', other.home.id], ['transition', other.transitions[0].id]])
    await post(`suggest missing ${kind}`, '/suggest', 404, { target_kind: kind, target_id: id });
  for (const [label, body] of Object.entries({ empty: {}, kind: { target_kind: 'layout', target_id: 'x' }, id: { target_kind: 'domain', target_id: '' }, note: { target_kind: 'domain', target_id: 'x', note: 1 },
    long: { target_kind: 'domain', target_id: 'x', note: 'x'.repeat(4001) } })) await post(`suggest invalid ${label}`, '/suggest', 400, body);
  await kit.request('suggest in an unknown project', { method: 'POST', path: '/api/projects/nowhere/studio/suggest', status: 403, body: {} });
  for (const call of kit.setup.cli.calls()) kit.record('claude call', call);
  await dumpGraph(kit);
}

export default {
  name: '05-studio-suggest',
  setup({ work }) {
    const cli = fakeCli(work, 'claude', claude);
    return { cli, env: { PRAEFORMA_CLAUDE_BIN: cli.bin, PRAEFORMA_CLAUDE_MODEL: 'haiku' } };
  },
  run: suggestions,
};
