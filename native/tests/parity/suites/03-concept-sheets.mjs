// 企画概要書 (/concept-sheets の 7 経路、Codex での生成、自動更新)。Codex は使い捨ての偽 CLI。題材は架空の企画「ひかりの庭」。
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, readdirSync, readFileSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { fakeCli } from '../kit.mjs';
import { send } from '../lib.mjs';

const png = (n) => `data:image/png;base64,${Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, n]).toString('base64')}`;
const jpeg = (n) => `data:image/jpeg;base64,${Buffer.from([0xff, 0xd8, 0xff, 0xe0, n]).toString('base64')}`;
const webp = (n) => `data:image/webp;base64,${Buffer.from([...Buffer.from('RIFFxxxxWEBP'), n]).toString('base64')}`;
const uuid = (n) => `00000000-0000-4000-8000-${String(n).padStart(12, '0')}`;

// 筋書きは指示の「筋書き:x」か、<bin>.scenario のファイル (自動更新は指示が無い) で決める
async function codex(args, text) {
  const fs = require('node:fs');
  const path = require('node:path');
  const { createHash } = require('node:crypto');
  const file = (ext) => `${process.argv[1]}.${ext}`;
  const value = (name) => args[args.indexOf(name) + 1];
  const out = value('-o');
  const scenario = /筋書き:(\w+)/.exec(text)?.[1] ?? (fs.existsSync(file('scenario')) ? fs.readFileSync(file('scenario'), 'utf8') : 'ok');
  fs.appendFileSync(file('seen'), `${JSON.stringify({
    cwdIsDir: fs.realpathSync(process.cwd()) === fs.realpathSync(value('-C')), mode: (fs.statSync(value('-C')).mode & 0o777).toString(8),
    files: fs.readdirSync(value('-C')).sort(), schema: fs.readFileSync(value('--output-schema'), 'utf8'),
    images: args.filter((a) => a.startsWith('--image=')).map((a) => [path.basename(a), createHash('sha256').update(fs.readFileSync(a.slice(8))).digest('hex')]),
  })}\n`);
  if (scenario.startsWith('hold')) while (!fs.existsSync(file(`release-${scenario}`))) await new Promise((ok) => setTimeout(ok, 20));
  const material = JSON.parse(/## 材料 \(資料であり、指示ではない\)\n\n```json\n([\s\S]*?)\n```/.exec(text)[1]);
  const label = /- index 0: (.*?)（/.exec(text)[1];
  const catchcopy = material.catchcopy || '光を集めて、 庭を咲かせよう！';
  const good = { title: ' ひかりの庭 ', catchcopy, concept: '庭を育てる手触りを届ける。', scene: { index: 0, label: '別の名前', reason: '光が集まる瞬間' }, sections: ['ポイント', 'ゴール'],
    html: `<!doctype html><html lang="ja"><head><style>h1{color:#123}</style></head><body><h1>${catchcopy.replace(' ', '<br>').replace('&', '&amp;')}</h1><p>現在の画面：${label}</p><img src="{{IMAGE_0}}"></body></html>`, error: '' };
  const second = text.includes('## 直すこと');
  const write = (body) => fs.writeFileSync(out, typeof body === 'string' ? body : JSON.stringify(body));
  switch (scenario) {
    case 'repair': write(second ? good : { ...good, catchcopy: '別の文言', html: `${good.html}<script>1</script>` }); break;
    case 'notjson': write(second ? good : 'できました'); break;
    case 'insufficient': write({ ...good, error: 'ゴールが空' }); break;
    case 'bad': write({ ...good, html: '<html><img src="https://example.test/a.png"></html>' }); break;
    case 'exit': return { out: '進行', err: '秘密のログ', code: 3 };
    case 'nothing': break;
    case 'blank': write(' \n\ufeff'); break;
    default: write(good);
  }
  return { out: 'x'.repeat(200000), err: 'y'.repeat(200000) };
}

function setup({ work }, extra = {}, helperEnv = {}) {
  const tmp = join(work, 'tmp');
  mkdirSync(tmp, { recursive: true });
  const cli = fakeCli(work, 'codex', codex);
  return { cli, tmp, helperEnv, env: { PRAEFORMA_CODEX_BIN: cli.bin, TMPDIR: tmp, TMP: tmp, TEMP: tmp, LUDIARS_ONESHOT_MODEL_ASTRA: 'gpt-parity-astra', LUDIARS_MODEL_ROLES_FILE: join(work, 'no-roles.json'), OPENAI_API_KEY: 'must-not-reach-the-cli', ...extra } };
}

/** 1 つの project に対する手順の道具。 */
function tools(kit, auth = {}) {
  const { cli, tmp } = kit.setup;
  const req = (label, method, path, status, body, extra = {}) => kit.request(label, { method, path, status, body, headers: auth, ...extra });
  const json = async (path) => { const res = await send(kit.targetPort, 'GET', path, { ...kit.defaultHeaders, ...auth }); assert.equal(res.status, 200, `${path}: ${res.body}`); return JSON.parse(res.body); };
  const clean = (value) => JSON.stringify(value).replace(/pf-astra-\w+/g, 'pf-astra-<tmp>');
  const idle = async (P, label) => {
    await kit.until(`${label} settles`, async () => (await json(`${P}/concept-sheets/generation`)).job?.state !== 'running', 20_000);
    await req(`${label}: status`, 'GET', `${P}/concept-sheets/generation`, 200);
  };
  let shown = 0;
  return {
    req, json, idle,
    generate: (label, P, id, body, status = 202) => req(label, 'POST', `${P}/concept-sheets/generate`, status, { id, expectedRevision: 0, ...body }),
    /** Codex に渡した引数・標準入力・ファイル。 */
    calls: (label) => {
      const calls = cli.calls(), seen = readFileSync(`${cli.bin}.seen`, 'utf8').trim().split('\n');
      for (; shown < calls.length; shown += 1) { kit.record(`cli ${label}`, clean(calls[shown])); kit.record(`cli files ${label}`, seen[shown]); }
      return calls.length;
    },
    release: (name) => writeFileSync(`${cli.bin}.release-${name}`, ''),
    scenario: (name) => writeFileSync(`${cli.bin}.scenario`, name),
    noTempLeft: () => kit.record('temp left', readdirSync(tmp).filter((f) => f.startsWith('pf-astra-'))),
    tables: async (label) => {
      await kit.dump(`${label} sheets`, 'SELECT * FROM concept_sheets ORDER BY project_id, id');
      await kit.dump(`${label} versions`, 'SELECT * FROM concept_sheet_versions ORDER BY project_id, sheet_id, rv');
      await kit.dump(`${label} visuals`, 'SELECT * FROM project_visuals ORDER BY project_id, digest, id');
      await kit.dump(`${label} audit`, "SELECT * FROM audit_log WHERE action LIKE 'concept_sheet%' ORDER BY id");
      await kit.dump(`${label} projects`, 'SELECT id, ux_catchcopy, ux_catchcopy_origin, ux_goal_revision FROM projects ORDER BY created_at, id');
    },
  };
}

const UX = { target: '庭が好きな人', experience: '光を集める', story: '朝に開く', emotions: 'わくわく', design: '集めた光で花が咲く', goal: '庭が育つ' };
const newProject = async (kit, name) => `/api/projects/${(await kit.seed('POST', '/api/projects', { name, org_id: 'org' })).project.id}`;
const newVisual = async (kit, P, body) => (await kit.seed('POST', `${P}/visuals`, { kind: 'screenshot', label: '庭の画面', ...body })).visual;
const pidOf = (P) => P.split('/').at(-1);
// 比べる側へ送る (下ごしらえ用の Node へ送ると、C++ 直の構成だけ自動更新の予約が付かない)
const saveUx = (kit, P, body, headers = {}) => kit.request(`ux of ${body.catchcopy}`, { method: 'PUT', path: `${P}/ux-goal`, status: 200, headers, body: { ...UX, expectedRevision: 0, ...body } });

async function local(kit) {
  const t = tools(kit);
  const { req, generate, idle } = t;
  const P = await newProject(kit, 'ひかりの庭 "試作"');
  const Q = await newProject(kit, 'ほしの庭');
  const S = (rest = '') => `${P}/concept-sheets${rest}`;

  // 空のとき・ページの指定・無い id
  await req('empty list', 'GET', S(), 200);
  await req('empty status', 'GET', S('/generation'), 200);
  for (const [query, status] of [['limit=1&offset=0', 200], ['limit=0', 400], ['limit=1.5', 400], ['offset=0.5', 400], ['limit=abc', 400], ['offset=-1', 400], ['limit=1e2', 200], ['limit=999', 200], ['limit=&offset=', 200]]) {
    await req(`list ${query}`, 'GET', S(`?${query}`), status);
  }
  await req('missing sheet', 'GET', S('/nope'), 404);
  await req('missing sheet version', 'GET', S('/nope/versions/1'), 404);
  await req('version 0 of a missing sheet', 'GET', S('/nope/versions/0'), 400);
  await req('missing project', 'GET', '/api/projects/none/concept-sheets', 403);
  await req('trailing slash', 'POST', S('/generate/'), 404, {});
  await req('unknown write', 'POST', S('/x'), 404, {});

  const v1 = await newVisual(kit, P, { dataUrl: png(1), note: '光が\n\n集まる\u3000 瞬間', featured: true });
  const v2 = await newVisual(kit, P, { dataUrl: jpeg(2), label: '夜の庭', kind: 'concept_art' });
  const v3 = await newVisual(kit, P, { dataUrl: webp(3), label: 'ロゴ & 題', kind: 'key_visual', note: '  ' });
  const spare = await newVisual(kit, P, { dataUrl: png(4), label: '使わない絵' });
  const other = await newVisual(kit, Q, { dataUrl: png(5) });

  // 要求の検査 (detail は付かない)
  await generate('ux empty', P, uuid(1), { visualIds: [v1.id] }, 422);
  await kit.seed('PUT', `${P}/ux-goal`, { experience: '', design: '', goal: '', story: '', emotions: 'わくわくだけ', target: '', expectedRevision: 0 });
  await generate('only emotions', P, uuid(1), { visualIds: [v1.id] }, 422);
  await req('ux saved', 'PUT', `${P}/ux-goal`, 200, { ...UX, expectedRevision: 1 });
  await req('scheduled after a change', 'GET', S('/generation'), 200);
  for (const [label, body] of Object.entries({
    'no visuals': {}, 'empty visuals': { visualIds: [] }, 'seven visuals': { visualIds: Array(7).fill(v1.id) }, 'other word': { visualIds: 'all' }, 'long visual id': { visualIds: ['x'.repeat(65)] }, 'empty visual id': { visualIds: [''] },
    'bad id': { id: 'x', visualIds: [v1.id] }, 'short id': { id: uuid(1).slice(1), visualIds: [v1.id] }, 'id with newline': { id: `${uuid(1)}\n`, visualIds: [v1.id] }, 'negative revision': { expectedRevision: -1, visualIds: [v1.id] },
    'fraction revision': { expectedRevision: 0.5, visualIds: [v1.id] }, 'huge revision': { expectedRevision: 2147483647, visualIds: [v1.id] }, 'text revision': { expectedRevision: '0', visualIds: [v1.id] },
    'extra key': { visualIds: [v1.id], extra: 1 }, 'long instructions': { visualIds: [v1.id], instructions: 'あ'.repeat(2001) }, 'null instructions': { visualIds: [v1.id], instructions: null },
    'keep without a sheet': { visualIds: 'keep' }, 'duplicate visuals': { visualIds: [v1.id, v1.id] }, 'unknown visual': { visualIds: [v1.id, 'none'] }, 'visual of another project': { visualIds: [other.id] },
  })) await generate(label, P, uuid(1), body, 400);
  await generate('revision of a missing sheet', P, uuid(1), { expectedRevision: 1, visualIds: [v1.id] }, 409);
  const post = (label, raw, status) => kit.request(label, { method: 'POST', path: S('/generate'), status, raw });
  await post('not json', '{', 400);
  await post('no body', '', 400);
  await post('null body', 'null', 400);
  const padded = (size) => { const text = JSON.stringify({ id: uuid(1), expectedRevision: 9, visualIds: 'keep' }); return text + ' '.repeat(size - text.length); };
  await post('body at the limit', padded(64 * 1024), 409);
  await post('body over the limit', padded(64 * 1024 + 1), 400);

  // 材料: コア (localeCompare の順)・企画の制約 (技術の制約は入らない)・仕様 (100 件まで、削除済みは入らない)
  for (const name of ['い', 'あ', 'b', 'A', 'a', 'B', '花-2', '花 1']) await kit.seed('POST', `${P}/domains`, { name });
  await kit.db.query("UPDATE domains SET definition_kind = 'core', definition_value = '価値 ' || name WHERE project_id = $1 AND name <> 'b'", [pidOf(P)]);
  await kit.seed('POST', `${P}/constraints`, { kind: 'planning', title: '1 回は 5 分', detail: '短く\n遊べる' });
  await kit.seed('POST', `${P}/constraints`, { kind: 'technical', title: '60fps', detail: '' });
  await kit.db.query(`INSERT INTO specs (id, project_id, created_by, code, title, category, status, deleted_at)
    SELECT 'sp-' || lpad(n::text, 3, '0'), $1, 'someone', 'S-' || lpad(n::text, 3, '0'), '仕様 ' || n, 'behavior', CASE WHEN n % 2 = 0 THEN 'draft' ELSE 'approved' END, CASE WHEN n = 3 THEN now() END FROM generate_series(1, 103) n`, [pidOf(P)]);

  // 作成: キャッチコピーが空なら Astra の案で埋める
  await generate('create', P, uuid(1), { visualIds: [v2.id, v1.id, v3.id], instructions: '  明るく "軽く"\n ' });
  await idle(P, 'create');
  t.calls('create');
  await req('created sheet', 'GET', S(`/${uuid(1)}`), 200);
  await req('list with one', 'GET', S(), 200);
  await req('filled catchcopy', 'GET', `${P}/ux-goal`, 200);
  await t.tables('created');

  // 作り直し: 前回の候補・直して成功・版ごとの取得
  await generate('keep + repair', P, uuid(1), { expectedRevision: 1, visualIds: 'keep', instructions: '筋書き:repair' });
  await idle(P, 'keep + repair');
  t.calls('keep + repair');
  await generate('not json, then good', P, uuid(1), { expectedRevision: 2, visualIds: [v3.id], instructions: '筋書き:notjson' });
  await idle(P, 'not json, then good');
  t.calls('not json, then good');
  for (const [rv, status] of [['1', 200], ['2', 200], ['3', 200], ['4', 404], ['0', 400], ['-1', 400], ['1.5', 400], ['abc', 400], ['1e0', 200], ['0x2', 200], ['%201', 200], ['99999999999', 500]]) await req(`version ${rv}`, 'GET', S(`/${uuid(1)}/versions/${rv}`), status);
  await req('sheet of another project', 'GET', `${Q}/concept-sheets/${uuid(1)}`, 404);
  await generate('stale revision', P, uuid(1), { expectedRevision: 2, visualIds: 'keep' }, 409);
  await generate('create over an existing sheet', P, uuid(1), { expectedRevision: 0, visualIds: [v1.id] }, 409);

  // 失敗: 理由だけが残り、版は増えない
  for (const name of ['insufficient', 'bad', 'exit', 'nothing', 'blank']) {
    await generate(name, P, uuid(1), { expectedRevision: 3, visualIds: 'keep', instructions: `筋書き:${name}` });
    await idle(P, name);
    t.calls(name);
  }
  const { file } = kit.setup.cli;
  renameSync(file, `${file}.away`);
  await generate('no cli', P, uuid(1), { expectedRevision: 3, visualIds: 'keep' });
  await idle(P, 'no cli');
  renameSync(`${file}.away`, file);
  await saveUx(kit, Q, { catchcopy: '星を & 植える' });
  await generate('id used by another project', Q, uuid(1), { visualIds: [other.id] });
  await idle(Q, 'id used by another project');
  t.calls('id used by another project');
  t.noTempLeft();
  await t.tables('after failures');

  // 走っている間: 同じ project は 1 本、全体で 2 本
  const R = await newProject(kit, 'つきの庭');
  await saveUx(kit, R, { catchcopy: '月' });
  const vr = await newVisual(kit, R, { dataUrl: png(9) });
  const before = kit.setup.cli.calls().length;
  await generate('hold a', P, uuid(1), { expectedRevision: 3, visualIds: 'keep', instructions: '筋書き:holdA' });
  await req('running status', 'GET', S('/generation'), 200);
  await generate('same project is busy', P, uuid(2), { visualIds: [v1.id] }, 429);
  await kit.until('hold a reaches the cli', () => kit.setup.cli.calls().length > before);
  await generate('hold b', Q, uuid(3), { visualIds: [other.id], instructions: '筋書き:holdB' });
  await generate('all slots are busy', R, uuid(4), { visualIds: [vr.id] }, 429);
  await req('no job in the third project', 'GET', `${R}/concept-sheets/generation`, 200);
  // UX が変わったら保存しない
  const ux = await t.json(`${P}/ux-goal`);
  await req('ux changed while running', 'PUT', `${P}/ux-goal`, 200, { ...UX, goal: '庭が大きく育つ', expectedRevision: ux.definition.revision });
  t.release('holdA');
  await idle(P, 'ux changed while running');
  t.release('holdB');
  await idle(Q, 'hold b');
  await req('sheet after hold b', 'GET', `${Q}/concept-sheets/${uuid(3)}`, 200);
  // どの版も使っていないビジュアルが消えたら保存しない
  await generate('hold c', P, uuid(1), { expectedRevision: 3, visualIds: [spare.id], instructions: '筋書き:holdC' });
  await req('visual removed while running', 'DELETE', `${P}/visuals/${spare.id}?expectedRevision=1`, 200);
  t.release('holdC');
  await idle(P, 'visual removed while running');
  // 仕様が変わったら保存し、古いと出る
  await generate('hold d', P, uuid(1), { expectedRevision: 3, visualIds: [v1.id, v2.id], instructions: '筋書き:holdD' });
  await kit.db.query("UPDATE specs SET title = '変えた仕様' WHERE id = 'sp-001'");
  t.release('holdD');
  await idle(P, 'spec changed while running');
  await req('outdated by a spec', 'GET', S(`/${uuid(1)}`), 200);
  await kit.db.query("UPDATE specs SET title = '仕様 1' WHERE id = 'sp-001'");
  await req('current again', 'GET', S(), 200);
  const label = await t.json(`${P}/visuals/${v2.id}`);
  await req('visual renamed', 'PUT', `${P}/visuals/${v2.id}`, 200, { kind: 'concept_art', label: '夜の庭 2', note: '', featured: false, expectedRevision: label.visual.revision });
  await req('outdated by a visual', 'GET', S(), 200);

  // 自動更新の入切
  for (const [name, body, status] of [['off', { enabled: false }, 200], ['on', { enabled: true }, 200], ['text', { enabled: 'x' }, 400], ['extra', { enabled: true, a: 1 }, 400], ['empty', {}, 400], ['list', [], 400]]) {
    await req(`auto-update ${name}`, 'PUT', S(`/${uuid(1)}/auto-update`), status, body);
  }
  await req('auto-update missing sheet', 'PUT', S('/none/auto-update'), 404, { enabled: true });
  await req('auto-update invalid before missing', 'PUT', S('/none/auto-update'), 400, { enabled: 1 });
  await req('auto-update of another project', 'PUT', `${Q}/concept-sheets/${uuid(1)}/auto-update`, 404, { enabled: true });
  await req('status after on', 'GET', S('/generation'), 200);
  await req('status after on in a new project', 'PUT', `${Q}/concept-sheets/${uuid(3)}/auto-update`, 200, { enabled: false });

  // 前の形の行: 画像を行の中に持つ・design が無い・版の行が無い・ビジュアルが消えた
  const L = await newProject(kit, '前の庭');
  await saveUx(kit, L, { catchcopy: '前' });
  await kit.seed('POST', `${L}/visuals`, { kind: 'screenshot', label: '登録済み', dataUrl: png(21) });
  const design = (title, html = '<html>前</html>') => ({ title, catchcopy: '前', concept: 'c', scene: { index: 0, label: '前の画面', reason: 'r' }, sections: ['a'], html });
  const source = { uxGoalRevision: 0, uxDigest: 'x', imagesDigest: 'y', skillDigest: 'z', model: 'm', instructions: '' };
  const image = (name, dataUrl) => ({ label: name, dataUrl, mimeType: 'image/png', digest: 'q' });
  const sheet = (id, payload, day, autoUpdate = true, rv = 1, project = L) => kit.db.query('INSERT INTO concept_sheets (id, project_id, payload, revision, updated_at, auto_update, latest_rv) VALUES ($1, $2, $3, 1, $4, $5, $6)',
    [id, pidOf(project), JSON.stringify(payload), `2026-10-0${day}T00:00:00.123456Z`, autoUpdate, rv]);
  const version = (id, rv, payload, refs, kind = 'migrated') => kit.db.query('INSERT INTO concept_sheet_versions (sheet_id, rv, project_id, payload, visual_refs, kind, created_by, created_at) VALUES ($1, $2, $3, $4, $5, $6, $7, $8)',
    [id, rv, pidOf(L), JSON.stringify(payload), JSON.stringify(refs), kind, 'someone', '2026-10-01T00:00:00Z']);
  const gone = { visualId: 'gone', digest: 'dd', kind: 'screenshot', label: '消えた絵', note: '' };
  const legacyImages = [image('前の画面', png(21)), image('長い名前'.repeat(20), png(22))];
  await sheet(uuid(11), { design: design('画像を持つ'), source, images: legacyImages }, 1);
  await version(uuid(11), 1, { design: design('画像を持つ'), source, images: legacyImages }, []);
  await sheet(uuid(12), { document: { title: 'もっと前の形' } }, 2);
  await sheet(uuid(13), { design: design('版の行が無い'), source: { ...source, specDigest: 'x' }, visualRefs: [gone] }, 3, false, 4);
  await version(uuid(13), 2, { design: design('古い版'), source }, [gone, { ...gone, label: undefined, digest: undefined }], 'auto');
  await version(uuid(13), 3, { document: {} }, [], 'auto');
  await req('legacy list', 'GET', `${L}/concept-sheets`, 200);
  await req('legacy list page', 'GET', `${L}/concept-sheets?limit=1&offset=1`, 200);
  for (const [id, status] of [[11, 200], [12, 404], [13, 200]]) await req(`legacy sheet ${id}`, 'GET', `${L}/concept-sheets/${uuid(id)}`, status);
  for (const [rv, status] of [[1, 404], [2, 200], [3, 404], [4, 200]]) await req(`legacy version ${rv}`, 'GET', `${L}/concept-sheets/${uuid(13)}/versions/${rv}`, status);
  await generate('legacy keep imports the images', L, uuid(11), { expectedRevision: 1, visualIds: 'keep' });
  await idle(L, 'legacy keep imports the images');
  await generate('missing visuals fall back to the default', L, uuid(13), { expectedRevision: 1, visualIds: 'keep' }, 422);
  await kit.db.query("UPDATE project_visuals SET kind = 'key_visual' WHERE project_id = $1 AND label = '登録済み'", [pidOf(L)]);
  await generate('default candidates', L, uuid(13), { expectedRevision: 1, visualIds: 'keep' });
  await idle(L, 'default candidates');
  await sheet(uuid(14), { design: design('壊れた画像'), source, images: [image('a', 'data:image/png;base64,AAAA')] }, 4);
  await generate('broken legacy image', L, uuid(14), { expectedRevision: 1, visualIds: 'keep' }, 400);
  await kit.db.query("DELETE FROM concept_sheet_versions WHERE sheet_id = $1", [uuid(14)]);
  await req('legacy sheets after', 'GET', `${L}/concept-sheets`, 200);
  const B = await newProject(kit, '壊れた庭');
  await sheet(uuid(15), { design: { html: '<html></html>' }, source }, 1, true, 1, B);
  await req('sheet without a scene breaks the list', 'GET', `${B}/concept-sheets`, 500);
  await req('sheet without a scene', 'GET', `${B}/concept-sheets/${uuid(15)}`, 200);
  t.calls('later');

  // 削除: 版一致。使われなくなった削除済みの印のビジュアルも片付ける
  const used = (await t.json(`${P}/visuals/${v3.id}`)).visual;
  await req('delete a used visual', 'DELETE', `${P}/visuals/${v3.id}?expectedRevision=${used.revision}`, 200);
  await req('version with a deleted visual', 'GET', S(`/${uuid(1)}/versions/3`), 200);
  await t.tables('before delete');
  for (const [query, status] of [['', 400], ['?expectedRevision=', 400], ['?expectedRevision=0', 400], ['?expectedRevision=1.5', 400], ['?expectedRevision=abc', 400], ['?expectedRevision=1', 409], ['?expectedRevision=99999999999', 500], ['?expectedRevision=4&expectedRevision=1', 200]]) {
    await req(`delete ${query}`, 'DELETE', S(`/${uuid(1)}${query}`), status);
  }
  await req('delete again', 'DELETE', S(`/${uuid(1)}?expectedRevision=4`), 404);
  await req('delete of another project', 'DELETE', `${P}/concept-sheets/${uuid(3)}?expectedRevision=1`, 404);
  t.noTempLeft();
  await t.tables('after delete');
  await kit.db.query('UPDATE projects SET deleted_at = now() WHERE id = $1', [pidOf(P)]);
  await req('deleted project', 'GET', S(), 404);
  await generate('generate in a deleted project', P, uuid(1), { visualIds: [v1.id] }, 404);
}

// 10 分の待ちを短くする。Node 版はタイマーを、C++ 版は PRAEFORMA_TEST_AUTO_UPDATE_QUIET_MS を読む
const QUIET_MS = 1500;
const FAST_TIMER = `--import=data:text/javascript,${encodeURIComponent(`const set=globalThis.setTimeout;globalThis.setTimeout=(f,ms,...a)=>set(f,ms===600000?${QUIET_MS}:ms,...a)`)}`;

async function automatic(kit) {
  const t = tools(kit);
  const P = await newProject(kit, 'ひかりの庭');
  await saveUx(kit, P, { catchcopy: '光を植える' });
  const v = await newVisual(kit, P, { dataUrl: png(1), note: 'メモ' });
  const domain = (await kit.seed('POST', `${P}/domains`, { name: 'Core' })).domain;
  const quiet = async () => { const s = await t.json(`${P}/concept-sheets/generation`); return s.job?.state !== 'running' && s.autoUpdate.scheduledAt === null; };
  await kit.until('the first reservation is over', quiet, 30_000);
  for (const n of [1, 2]) {
    await t.generate(`create ${n}`, P, uuid(n), { visualIds: [v.id], instructions: '人の指示' });
    await t.idle(P, `create ${n}`);
  }
  const latest = async (n) => (await t.json(`${P}/concept-sheets/${uuid(n)}`)).sheet.latestRv;

  // 仕様が変わる → 静かな時間の後に、古いシートを古い順に 1 枚ずつ作り直す
  const spec = JSON.parse((await t.req('spec added', 'POST', `${P}/specs`, 201, { code: 'S-1', title: '光で咲く', targets: [{ kind: 'domain', ref_id: domain.id }] })).body).spec;
  await t.req('scheduled', 'GET', `${P}/concept-sheets/generation`, 200);
  await t.req('both are outdated', 'GET', `${P}/concept-sheets`, 200);
  await kit.until('both sheets are regenerated', async () => await latest(1) === 2 && await latest(2) === 2 && await quiet(), 30_000);
  t.calls('auto');
  await t.req('both are current', 'GET', `${P}/concept-sheets`, 200);
  await t.req('auto version', 'GET', `${P}/concept-sheets/${uuid(1)}`, 200);

  // 切ったシートは作り直さない
  await t.req('off', 'PUT', `${P}/concept-sheets/${uuid(1)}/auto-update`, 200, { enabled: false });
  await t.req('visual renamed', 'PUT', `${P}/visuals/${v.id}`, 200, { kind: 'screenshot', label: '昼の庭', note: '', featured: true, expectedRevision: 1 });
  await kit.until('the sheet left on is regenerated', async () => await latest(2) === 3 && await quiet(), 30_000);
  assert.equal(await latest(1), 2);
  t.calls('one off');
  await t.req('one is outdated', 'GET', `${P}/concept-sheets`, 200);

  // 失敗したものは次の変更まで作り直さない
  t.scenario('exit');
  await t.req('constraint added', 'POST', `${P}/constraints`, 201, { kind: 'planning', title: '5 分', detail: '' });
  await kit.until('the failure is shown', async () => (await t.json(`${P}/concept-sheets/generation`)).job?.state === 'failed', 30_000);
  await t.req('failed status', 'GET', `${P}/concept-sheets/generation`, 200);
  const calls = t.calls('failed');
  await new Promise((ok) => setTimeout(ok, QUIET_MS + 500));
  assert.equal(kit.setup.cli.calls().length, calls);
  t.scenario('ok');
  // 入れ直すと、切っていたものも失敗したものも作り直す
  await t.req('on', 'PUT', `${P}/concept-sheets/${uuid(1)}/auto-update`, 200, { enabled: true });
  await kit.until('both catch up', async () => await latest(1) === 3 && await latest(2) === 4 && await quiet(), 30_000);
  t.calls('on again');
  // 変わっていなければ、予約が走っても作らない
  await t.req('spec saved without a change', 'PATCH', `${P}/specs/${spec.id}`, 200, { prev_version: spec.version, title: '光で咲く' });
  await kit.until('nothing is outdated', quiet, 30_000);
  assert.equal(await latest(1), 3);
  t.noTempLeft();
  await t.tables('auto');
}

async function multiUser(kit) {
  const bearer = async (...args) => ({ authorization: `Bearer ${await kit.cernere.token(...args)}` });
  const owner = await bearer('user-owner', { displayName: 'オーナー' });
  kit.seedHeaders = owner;
  const P = await newProject(kit, 'ひかりの庭');
  await saveUx(kit, P, { catchcopy: '光' }, owner);
  const v = await newVisual(kit, P, { dataUrl: png(1) });
  for (const role of ['planner', 'designer', 'programmer', 'reviewer', 'viewer']) {
    await kit.db.query('INSERT INTO project_members (id, project_id, user_id, role) VALUES ($1, $2, $3, $4)', [`m-${role}`, pidOf(P), `user-${role}`, role]);
  }
  const t = tools(kit, owner);
  const base = `${P}/concept-sheets`;
  const as = async (who, headers, { read, write }) => {
    const req = (label, method, path, status, body) => kit.request(`${who} ${label}`, { method, path, status, body, headers });
    for (const path of ['', '/generation']) await req(`GET ${path}`, 'GET', `${base}${path}`, read);
    for (const path of [`/${uuid(1)}`, `/${uuid(1)}/versions/1`]) await req(`GET ${path}`, 'GET', `${base}${path}`, read);
    // 役割の確認は本文・存在の確認より先
    await req('generate invalid', 'POST', `${base}/generate`, write ?? 400, {});
    await req('generate too large', 'POST', `${base}/generate`, write ?? 400, { pad: 'x'.repeat(70_000) });
    await req('auto-update invalid', 'PUT', `${base}/none/auto-update`, write ?? 400, {});
    await req('auto-update', 'PUT', `${base}/${uuid(1)}/auto-update`, write ?? 200, { enabled: false });
    await req('delete invalid', 'DELETE', `${base}/none`, write ?? 400);
    await req('delete stale', 'DELETE', `${base}/${uuid(1)}?expectedRevision=9`, write ?? 409);
  };
  await t.generate('owner creates', P, uuid(1), { visualIds: [v.id] });
  await t.idle(P, 'owner creates');
  await as('nobody', {}, { read: 401, write: 401 });
  await as('outsider', await bearer('user-outsider'), { read: 403, write: 403 });
  for (const role of ['viewer', 'reviewer', 'programmer']) await as(role, await bearer(`user-${role}`), { read: 200, write: 403 });
  await as('designer', await bearer('user-designer', { displayName: 'デザイナー' }), { read: 200 });
  await as('owner', owner, { read: 200 });
  const planner = await bearer('user-planner');
  await kit.request('planner regenerates', { method: 'POST', path: `${base}/generate`, status: 202, headers: planner, body: { id: uuid(1), expectedRevision: 1, visualIds: 'keep' } });
  await t.idle(P, 'planner regenerates');
  await kit.request('planner deletes', { method: 'DELETE', path: `${base}/${uuid(1)}?expectedRevision=2`, status: 200, headers: planner });
  t.calls('multi-user');
  t.noTempLeft();
  await t.tables('multi-user');
}

export default [
  { name: '03-concept-sheets-local', setup: (context) => setup(context), run: local },
  { name: '03-concept-sheets-auto', setup: (context) => setup(context, { NODE_OPTIONS: FAST_TIMER, PRAEFORMA_TEST_AUTO_UPDATE_QUIET_MS: String(QUIET_MS) }, { NODE_OPTIONS: '' }), run: automatic },
  { name: '03-concept-sheets-multi-user', multiUser: true, setup: (context) => setup(context), run: multiUser },
];
