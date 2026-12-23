// native/tests/areas/10_acceptance_events_tests.cpp が突き合わせる期待値を、Node 版の実装から作る。
//   node --import tsx native/tools/gen-10-acceptance-events.mjs > native/tests/fixtures/10-acceptance-events.json
import { evalPattern } from '../../server/src/lib/event-buffer.ts';
import { compareSnapshot } from '../../server/src/lib/branch-snapshot/compare.ts';
import { buildSnapshotFiles } from '../../server/src/lib/branch-snapshot/snapshot-files.ts';
import { parseBranchList } from '../../server/src/lib/branch-snapshot/snapshot-git.ts';
import { stableJson } from '../../server/src/lib/branch-snapshot/stable-json.ts';

// event の列。間隔は式の時間の境目 (ちょうど・1 つ超え) に合わせる
const events = {
  none: [],
  one: [['spawn', 1000]],
  hit: [['spawn', 1000], ['move', 1200], ['hit', 1500], ['hit', 2000], ['hit', 2001], ['敵が出る', 6000]],
  back: [['hit', 5000], ['spawn', 4000], ['hit', 4500]],
  empty_name_like: [['0', 1], ['1', 2], ['true', 3], ['null', 4], ['[object Object]', 5]],
};

const patterns = [
  // sequence
  '{"sequence":[{"name":"spawn"},{"name":"hit"}]}',
  ...[499, 500, 501].map((ms) => `{"sequence":[{"name":"spawn"},{"name":"hit"}],"within_ms":${ms}}`),
  '{"sequence":[{"name":"hit"},{"name":"spawn"}]}', '{"sequence":[{"name":"hit"},{"name":"hit"},{"name":"hit"},{"name":"hit"}]}',
  '{"sequence":[{"name":"敵が出る"}]}', '{"sequence":[{}]}', '{"sequence":[{},{}],"within_ms":100}', '{"sequence":[{"name":""},{"name":null},{"name":0}]}',
  '{"sequence":[]}', '{"sequence":[null]}', '{"sequence":[0]}', '{"sequence":[""]}', '{"sequence":[false]}', '{"sequence":[5,"x",true,[]]}', '{"sequence":[{"name":"spawn"},null,{"name":"hit"}]}',
  '{"sequence":null}', '{"sequence":5}', '{"sequence":true}', '{"sequence":{}}', '{"sequence":""}', '{"sequence":"ab"}', '{"sequence":"😀"}', '{"sequence":"abcdefghij"}',
  '{"sequence":{"0":{"name":"spawn"},"1":{"name":"hit"},"length":2}}', '{"sequence":{"0":{"name":"spawn"},"length":"1"}}', '{"sequence":{"0":{"name":"spawn"},"length":1.0}}',
  '{"sequence":[{"name":1}]}', '{"sequence":[{"name":true}]}', '{"sequence":[{"name":{}}]}', '{"sequence":[{"name":["spawn"]}]}',
  ...['null', '"500"', '" 499 "', '""', '"x"', 'true', '[]', '[499]', '[[600]]', '[1,2]', '[null]', '{}', '1e400', '-1e400', '-0', '1e21', '499.5', '"0x1f4"', '"Infinity"'].map((v) => `{"sequence":[{"name":"spawn"},{"name":"hit"}],"within_ms":${v}}`),
  // count
  ...['"ge":3', '"ge":4', '"le":3', '"le":2', '"eq":3', '"eq":2', '"eq":"3"', '"eq":null', '"eq":0', '"ge":"3"', '"ge":null', '"le":null', '"ge":"x"', '"ge":[4]', '"ge":1,"le":2', '"ge":4,"le":9', '"eq":3,"ge":9', '"ge":3.5', '"ge":true', '"ge":{}'].map((v) => `{"count":{"name":"hit"},${v}}`),
  ...['500', '1000', '1001', '999', '0', '-1', 'null', '"1000"', '"x"', '{}', '1e400', '[1000]'].map((v) => `{"count":{"name":"hit"},"ge":2,"within_ms":${v}}`),
  '{"count":{"name":"hit"}}', '{"count":{}}', '{"count":null}', '{"count":0}', '{"count":"hit"}', '{"count":[]}', '{"count":{"name":"敵が出る"},"eq":1}', '{"count":{"name":"hit"},"within_ms":{"b":1,"a":[1,null]}}',
  '{"count":{"name":"hit"},"count":{"name":"move"},"eq":1}',
  // within
  ...['500', '499', '501', '0', 'null', '"500"', '"x"', '[]', '1e400', 'true'].map((v) => `{"within_ms":${v},"must_emit":{"name":"hit"}}`),
  '{"must_emit":{"name":"hit"}}', '{"must_emit":{"name":"none"},"within_ms":10}', '{"must_emit":null}', '{"must_emit":{}}', '{"must_emit":3,"within_ms":1}',
  // 種類が重なる・知らない・object でない・壊れている
  '{"must_emit":{"name":"hit"},"count":{"name":"hit"},"sequence":[{"name":"hit"}]}', '{"must_emit":{"name":"hit"},"count":{"name":"hit"},"within_ms":1}',
  '{}', '{"Sequence":[]}', '{"within_ms":5}', '{"__proto__":{"sequence":[]}}', '[]', '["sequence"]', '[{"sequence":[]}]', 'null', '5', 'true', '"sequence"',
  '', ' ', '{', '{"sequence":[}', "{'count':1}", 'spawn のあとに hit', '\ufeff{}', 'return events.length > 3;',
];

const evaluated = [];
for (const [name, list] of Object.entries(events)) {
  for (const expression of patterns) {
    let expected;
    try {
      const r = evalPattern(list.map(([n, ts]) => ({ name: n, ts })), expression);
      expected = [r.status, r.observed === undefined ? null : JSON.stringify(r.observed), r.errorMessage === undefined ? null : JSON.stringify(r.errorMessage)];
    } catch {
      expected = null; // TypeError (ルートでは 500)
    }
    evaluated.push([name, expression, expected]);
  }
}

// 写し: stableJson と比較
const model = {
  projectName: '見本 "A"', anatomiaRepo: null,
  screens: [{ id: 's1', name: 'タイトル', description: null, kind: 'screen', domainName: null, anatomiaDomain: null, widgets: [], requirements: [] }],
  transitions: [{ id: 't1', fromLayoutId: 's1', toLayoutId: 's1', sourcePlacementId: null, trigger: 'tap', condition: '', label: null, ordinal: 0 }],
  domains: [], ccLinks: [{ targetKind: 'layout', targetId: 's1', ccKind: 'run', ccId: 'c1', status: 'done' }],
};
const stableInputs = [
  model, [], {}, null, 'x', 1e21, { b: 1, a: { d: [], c: {} } }, { あ: 1, '😀': 2, '\uffee': 3, Z: 4, a: 5 },
  { createdBy: 1, By: 2, by: 3, actorUserId: 4, userId: 5, DisplayName: 6, displayName: 7, displayNames: 8, list: [{ updatedBy: 'x', n: 1 }] },
  { t: '改行\n"\\\u2028\u0001', n: [0.1, -0, 1e-7, 123456789012345680000] },
];
const current = buildSnapshotFiles(model, '1.2.3');
const asMap = (files) => Object.fromEntries(files.map((f) => [f.path, f.content]));
const manifest = (value) => ({ ...asMap(current), '.praeforma/manifest.json': typeof value === 'string' ? value : JSON.stringify(value) });
const good = { format: 1, project: 'p', specVersion: '0.9.0', files: [] };
const without = (key) => { const { [key]: _, ...rest } = good; return rest; };
const branches = [
  {}, asMap(current), { ...asMap(current), '.praeforma/notes.md': '人のメモ' }, { '.praeforma/notes.md': 'だけ' },
  { ...asMap(current), '.praeforma/spec.md': current[2].content.replace('\n', '\r\n') }, { ...asMap(current), '.praeforma/flow.mmd': '' },
  Object.fromEntries(Object.entries(asMap(current)).filter(([path]) => !path.endsWith('model.json'))),
  { ...manifest({ ...good, files: ['.praeforma/old.md', '.praeforma/あ.md', '.praeforma/none.md'] }), '.praeforma/old.md': '1', '.praeforma/あ.md': '2', '.praeforma/B.md': '3' },
  ...['{', '', 'null', '[]', '5', '"x"', `\ufeff${JSON.stringify(good)}`, `${JSON.stringify(good)} `, { ...good, format: '1' }, { ...good, format: 1.5 }, { ...good, files: ['a', 1] }, { ...good, files: {} }, { ...good, extra: 1 },
    { ...good, specVersion: null }, { ...good, project: 1 }, without('format'), without('project'), without('specVersion'), without('files')].map(manifest),
];
const c40 = 'a'.repeat(40);
const lists = ['', '\n', `main\t${c40}\t2026-01-01T00:00:00+09:00\n`, `a\t${c40}\n b \t${c40}\tx\ty\n\t${c40}\tz\n`, `x\t${'A'.repeat(40)}\td`, `x\t${'a'.repeat(39)}\td`, `x\t${'0'.repeat(64)}\td\r\ny\t${'0'.repeat(65)}\td`, `機能/一覧\t${c40}\td`, `\u3000z\t${c40}\td\u00a0`];

process.stdout.write(`${JSON.stringify({
  events, evaluated, model,
  stable: stableInputs.map((value) => [JSON.stringify(value), stableJson(value)]),
  files: current,
  compared: branches.map((files) => [files, JSON.stringify(compareSnapshot(current, new Map(Object.entries(files))))]),
  lists: lists.map((text) => [text, parseBranchList(text)]),
}, null, 1)}\n`);
